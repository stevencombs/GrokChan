// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "hang_diag.hpp"

#if CONFIG_GROKCHAN_DIAG

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <type_traits>

#include <M5Unified.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "avatar/expression.hpp"
#include "led_task.hpp"
#include "shared_state.hpp"

namespace stackchan::app {

namespace {

constexpr const char* kTag = "hb";

// 'GCK' + layout version in the low byte. A mismatch (power-on, or a
// firmware whose RTC image changed) is treated as the first boot.
constexpr std::uint32_t kRtcMagic = 0x47434B01u;

// Hot paths (mic streaming, LED refresh, M5.update) log this many entries,
// then only when the call exceeds kSlowUs.
constexpr std::uint32_t kHotLogEntries = 8;
constexpr std::int64_t kSlowUs = 50'000;

// POD on purpose: a constructor or a static initializer would clear the
// breadcrumb on every boot. volatile so each task reloads the other tasks'
// writes (the heartbeat loop otherwise looks like a pure reader to LTO).
struct RtcTrace {
    volatile std::uint32_t magic;
    volatile std::uint32_t boots;
    volatile std::uint32_t last_reset_reason;
    volatile std::uint32_t last_uptime_ms;
    volatile std::uint32_t last_stage;
    volatile std::uint32_t stage_conv;
    volatile std::uint32_t stage_led;
    volatile std::uint32_t stage_ui;
};

static_assert(sizeof(RtcTrace) == 32, "RTC breadcrumb layout changed; bump kRtcMagic");
static_assert(std::is_trivially_constructible_v<RtcTrace>);
static_assert(std::is_trivially_destructible_v<RtcTrace>);

RTC_NOINIT_ATTR RtcTrace g_rtc;

std::atomic<SharedState*> g_state{nullptr};
bool g_heartbeat_started = false;

// Indexed by DiagStage. Each id is written by one task, so the counters
// do not need a lock.
std::uint32_t g_hot_entries[14]{};

const char* reset_reason_name(unsigned reason) {
    switch (reason) {
    case ESP_RST_UNKNOWN:
        return "UNKNOWN";
    case ESP_RST_POWERON:
        return "POWERON";
    case ESP_RST_EXT:
        return "EXT";
    case ESP_RST_SW:
        return "SW";
    case ESP_RST_PANIC:
        return "PANIC";
    case ESP_RST_INT_WDT:
        return "INT_WDT";
    case ESP_RST_TASK_WDT:
        return "TASK_WDT";
    case ESP_RST_WDT:
        return "WDT";
    case ESP_RST_DEEPSLEEP:
        return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:
        return "BROWNOUT";
    case ESP_RST_SDIO:
        return "SDIO";
    case ESP_RST_USB:
        return "USB";
    case ESP_RST_JTAG:
        return "JTAG";
    case ESP_RST_EFUSE:
        return "EFUSE";
    case ESP_RST_PWR_GLITCH:
        return "PWR_GLITCH";
    case ESP_RST_CPU_LOCKUP:
        return "CPU_LOCKUP";
    default:
        return "?";
    }
}

const char* stage_name(std::uint32_t id) {
    switch (static_cast<DiagStage>(id)) {
    case DiagStage::None:
        return "none";
    case DiagStage::Boot:
        return "boot";
    case DiagStage::ListenSpkEndEnter:
        return "listen_spk_end_enter";
    case DiagStage::ListenSpkEndExit:
        return "listen_spk_end_exit";
    case DiagStage::ListenMic0Enter:
        return "listen_mic0_enter";
    case DiagStage::ListenMic0Exit:
        return "listen_mic0_exit";
    case DiagStage::ListenMic1Enter:
        return "listen_mic1_enter";
    case DiagStage::ListenMic1Exit:
        return "listen_mic1_exit";
    case DiagStage::MicRecordEnter:
        return "mic_record_enter";
    case DiagStage::MicRecordExit:
        return "mic_record_exit";
    case DiagStage::LedRefreshEnter:
        return "led_refresh_enter";
    case DiagStage::LedRefreshExit:
        return "led_refresh_exit";
    case DiagStage::M5UpdateEnter:
        return "m5_update_enter";
    case DiagStage::M5UpdateExit:
        return "m5_update_exit";
    default:
        return nullptr;
    }
}

void format_stage(char* out, std::size_t n, std::uint32_t id) {
    if (const char* name = stage_name(id); name != nullptr) {
        std::snprintf(out, n, "%s", name);
    } else {
        std::snprintf(out, n, "unknown#%u", static_cast<unsigned>(id));
    }
}

const char* voice_name(int voice) {
    switch (voice) {
    case static_cast<int>(avatar::VoiceState::Idle):
        return "Idle";
    case static_cast<int>(avatar::VoiceState::Listening):
        return "Listening";
    case static_cast<int>(avatar::VoiceState::Thinking):
        return "Thinking";
    case static_cast<int>(avatar::VoiceState::Speaking):
        return "Speaking";
    default:
        return "?";
    }
}

const char* session_name(int session) {
    switch (static_cast<ConvStatus>(session)) {
    case ConvStatus::Disabled:
        return "Disabled";
    case ConvStatus::WaitingWifi:
        return "WaitingWifi";
    case ConvStatus::Connecting:
        return "Connecting";
    case ConvStatus::Listening:
        return "Listening";
    case ConvStatus::Talking:
        return "Talking";
    case ConvStatus::Yielded:
        return "Yielded";
    case ConvStatus::Reconnecting:
        return "Reconnecting";
    case ConvStatus::Error:
        return "Error";
    case ConvStatus::Idle:
        return "Idle";
    default:
        return "?";
    }
}

void note_stage(DiagOwner owner, DiagStage stage) {
    const auto id = static_cast<std::uint32_t>(stage);
    g_rtc.last_stage = id;
    switch (owner) {
    case DiagOwner::Conv:
        g_rtc.stage_conv = id;
        break;
    case DiagOwner::Led:
        g_rtc.stage_led = id;
        break;
    case DiagOwner::Ui:
        g_rtc.stage_ui = id;
        break;
    }
}

void set_all_stages(DiagStage stage) {
    const auto id = static_cast<std::uint32_t>(stage);
    g_rtc.last_stage = id;
    g_rtc.stage_conv = id;
    g_rtc.stage_led = id;
    g_rtc.stage_ui = id;
}

void heartbeat_task(void* /*arg*/) {
    std::uint32_t n = 0;
    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000));
        ++n;

        // Stamp RTC before the log call. A USB-Serial-JTAG write that blocks
        // still leaves this uptime for the next boot.
        const auto uptime_ms = static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
        g_rtc.last_uptime_ms = uptime_ms;

        int voice = -1;
        int session = -1;
        int mv = -1;
        int ma = 0;
        if (SharedState* state = g_state.load(std::memory_order_acquire); state != nullptr) {
            voice = static_cast<int>(state->conv.voice_state.load(std::memory_order_relaxed));
            session = static_cast<int>(state->conv.status.load(std::memory_order_relaxed));
            mv = state->battery.mv.load(std::memory_order_relaxed);
            ma = state->battery.ma.load(std::memory_order_relaxed);
        }

        // Queued mic buffers (0..2). Member read only — no I2C.
        const unsigned mic = static_cast<unsigned>(M5.Mic.isRecording());
        const unsigned heap_free = static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        const unsigned heap_min = static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
        const unsigned heap_largest = static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        const unsigned led_loops = led_task_loops();

        char bat[32];
        if (mv < 0) {
            std::snprintf(bat, sizeof(bat), "na");
        } else {
            std::snprintf(bat, sizeof(bat), "%dmV/%dmA", mv, ma);
        }

        char st_last[32];
        char st_conv[32];
        char st_led[32];
        char st_ui[32];
        format_stage(st_last, sizeof(st_last), g_rtc.last_stage);
        format_stage(st_conv, sizeof(st_conv), g_rtc.stage_conv);
        format_stage(st_led, sizeof(st_led), g_rtc.stage_led);
        format_stage(st_ui, sizeof(st_ui), g_rtc.stage_ui);

        ESP_LOGI(kTag,
                 "uptime=%u voice=%d(%s) session=%d(%s) mic=%u bat=%s "
                 "heap=%u min=%u largest=%u led_loops=%u n=%u "
                 "stage=%s conv=%s led=%s ui=%s",
                 uptime_ms, voice, voice_name(voice), session, session_name(session), mic, bat, heap_free, heap_min,
                 heap_largest, led_loops, n, st_last, st_conv, st_led, st_ui);
    }
}

} // namespace

DiagSpan::DiagSpan(DiagOwner owner, DiagStage enter, DiagStage leave, const char* name, bool hot)
    : owner_(owner), leave_(leave), name_(name != nullptr ? name : "?"), hot_(hot), n_(0),
      t0_us_(esp_timer_get_time()) {
    note_stage(owner_, enter);
    if (hot_) {
        const auto idx = static_cast<std::size_t>(enter);
        if (idx < sizeof(g_hot_entries) / sizeof(g_hot_entries[0])) {
            n_ = ++g_hot_entries[idx];
        }
    }
    if (!hot_ || n_ <= kHotLogEntries) {
        if (hot_) {
            ESP_LOGI(kTag, "stage %s enter n=%u", name_, n_);
        } else {
            ESP_LOGI(kTag, "stage %s enter", name_);
        }
    }
}

DiagSpan::~DiagSpan() {
    const std::int64_t dt_us = esp_timer_get_time() - t0_us_;
    note_stage(owner_, leave_);
    const bool slow = dt_us > kSlowUs;
    if (hot_ && n_ > kHotLogEntries && !slow) {
        return;
    }
    if (hot_) {
        ESP_LOGI(kTag, "stage %s leave dt=%lldus%s n=%u", name_, static_cast<long long>(dt_us), slow ? " slow" : "",
                 n_);
    } else {
        ESP_LOGI(kTag, "stage %s leave dt=%lldus%s", name_, static_cast<long long>(dt_us), slow ? " slow" : "");
    }
}

void diag_boot_note() {
    const auto reason = static_cast<unsigned>(esp_reset_reason());
    const bool first = g_rtc.magic != kRtcMagic;
    if (first) {
        g_rtc.magic = kRtcMagic;
        g_rtc.boots = 1;
        g_rtc.last_reset_reason = reason;
        g_rtc.last_uptime_ms = 0;
        set_all_stages(DiagStage::Boot);
        ESP_LOGW(kTag,
                 "prev boot: reason=%u(%s) last_uptime=0 last_stage=none boots=1 "
                 "conv=none led=none ui=none (first init)",
                 reason, reset_reason_name(reason));
        return;
    }

    const std::uint32_t prev_uptime = g_rtc.last_uptime_ms;
    char st_last[32];
    char st_conv[32];
    char st_led[32];
    char st_ui[32];
    format_stage(st_last, sizeof(st_last), g_rtc.last_stage);
    format_stage(st_conv, sizeof(st_conv), g_rtc.stage_conv);
    format_stage(st_led, sizeof(st_led), g_rtc.stage_led);
    format_stage(st_ui, sizeof(st_ui), g_rtc.stage_ui);

    g_rtc.boots += 1;
    g_rtc.last_reset_reason = reason;
    g_rtc.last_uptime_ms = 0;
    set_all_stages(DiagStage::Boot);

    // reason is why THIS boot happened, i.e. how the previous run ended.
    // last_uptime / last_stage are what that run left in RTC.
    ESP_LOGW(kTag,
             "prev boot: reason=%u(%s) last_uptime=%u last_stage=%s boots=%u "
             "conv=%s led=%s ui=%s",
             reason, reset_reason_name(reason), prev_uptime, st_last, g_rtc.boots, st_conv, st_led, st_ui);
}

void diag_start_heartbeat() {
    if (g_heartbeat_started) {
        return;
    }
    g_heartbeat_started = true;
    // 4 KB: the line formats four stage names plus the heap figures.
    const BaseType_t ok = xTaskCreatePinnedToCore(heartbeat_task, "hb", 4096, nullptr, 3, nullptr, 0);
    if (ok != pdPASS) {
        g_heartbeat_started = false;
        ESP_LOGE(kTag, "heartbeat task create failed");
    }
}

void diag_attach_state(SharedState* state) {
    g_state.store(state, std::memory_order_release);
}

} // namespace stackchan::app

#endif // CONFIG_GROKCHAN_DIAG
