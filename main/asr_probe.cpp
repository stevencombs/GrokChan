// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
//
// [ASR Phase 0] Start esp-sr AFE + WakeNet on device and (1) measure internal
// RAM used and left, (2) confirm the Japanese wake word "Konnichiha ESP".
// Assumes cores3 with the camera off. The heap log here is the go/no-go.
#include "asr_probe.hpp"

#include "sdkconfig.h"

#if defined(CONFIG_STACKCHAN_ASR_ENABLED)

#include <atomic>
#include <cstdint>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <M5Unified.h>
#include <esp_timer.h>

#include "shared_state.hpp"
#include "avatar/expression.hpp"
#include "avatar/expression_controller.hpp"
#include "settings_sinks.hpp"

#include "esp_afe_config.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_wn_models.h"  // ESP_WN_PREFIX
#include "model_path.h"

namespace {

constexpr const char* kTag = "asr";

const esp_afe_sr_iface_t* g_afe = nullptr;
esp_afe_sr_data_t* g_afe_data = nullptr;
stackchan::app::SharedState* g_state = nullptr;

// Set while the reply is being spoken. Mic and speaker share I2S exclusively,
// so a wake-word hit raises this to make feed_task drop the mic and let the
// speaker take I2S. feed_task takes the mic back when speech ends.
std::atomic<bool> g_speaking{false};

void log_heap(const char* when) {
    ESP_LOGI(kTag, "heap[%s]: INT free=%u largest=%u | DMA largest=%u | PSRAM free=%u", when,
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}

// Mic feed task: push 16 kHz mono to the AFE in chunks. Pauses while speaking.
void feed_task(void*) {
    const int chunk = g_afe->get_feed_chunksize(g_afe_data);
    const int ch = g_afe->get_channel_num(g_afe_data);
    auto* buf = static_cast<int16_t*>(
        heap_caps_malloc(sizeof(int16_t) * chunk * ch, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        ESP_LOGE(kTag, "feed buf alloc failed (%d samples)", chunk * ch);
        vTaskDelete(nullptr);
        return;
    }
    // Same exclusive handoff as mic_lip_sync_task: Speaker.end(), wait for I2S
    // to settle, then Mic.begin(). Skipping the settle leaves the I2S driver
    // installed and Mic.begin fails with "controller occupied".
    constexpr TickType_t kI2sSettle = pdMS_TO_TICKS(20);
    bool mic_owned = false;
    bool spk_played = false;
    int64_t speak_since = 0;
    for (;;) {
        // While a reply is requested (g_speaking) or audio is playing, drop the mic and give I2S to the speaker.
        const bool speaking = g_speaking.load(std::memory_order_relaxed);
        if (speaking || M5.Speaker.isPlaying()) {
            if (mic_owned) {
                M5.Mic.end();
                vTaskDelay(kI2sSettle);
                mic_owned = false;
            }
            if (M5.Speaker.isPlaying()) spk_played = true;
            if (speaking) {
                const int64_t now = esp_timer_get_time() / 1000;
                if (speak_since == 0) speak_since = now;
                // Speech is done once playback started and stopped, or the synth-plus-play timeout fires.
                if ((spk_played && !M5.Speaker.isPlaying()) || (now - speak_since > 6000)) {
                    g_speaking.store(false, std::memory_order_relaxed);
                    spk_played = false;
                    speak_since = 0;
                }
            }
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        if (!mic_owned) {
            M5.Speaker.end();
            vTaskDelay(kI2sSettle);
            if (!M5.Mic.begin()) {
                ESP_LOGW(kTag, "M5.Mic.begin failed; retry in 1s");
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            mic_owned = true;
            ESP_LOGI(kTag, "mic acquired; feeding AFE");
        }
        // The AFE expects 1 channel times feed_chunksize samples.
        if (!M5.Mic.record(buf, chunk, 16000, false)) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        for (int i = 0; i < 100 && M5.Mic.isRecording(); ++i) vTaskDelay(pdMS_TO_TICKS(2));
        // Spot-check the raw mic amplitude (throttled).
        static int fc = 0; static int amax = 0;
        for (int i = 0; i < chunk; ++i) { int a = buf[i] < 0 ? -buf[i] : buf[i]; if (a > amax) amax = a; }
        if (++fc % 50 == 0) { ESP_LOGI(kTag, "mic raw |max|=%d", amax); amax = 0; }
        g_afe->feed(g_afe_data, buf);
    }
}

// Detect task: fetch from the AFE and watch for the wake word.
void detect_task(void*) {
    int cnt = 0;
    float vmax = -999.0f;
    for (;;) {
        afe_fetch_result_t* r = g_afe->fetch(g_afe_data);
        if (r == nullptr) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (r->data_volume > vmax) vmax = r->data_volume;
        if (++cnt % 30 == 0) {  // show that the mic is hearing (silence is about -70 dB; speech rises)
            ESP_LOGI(kTag, "listening... vol max=%.1fdB", static_cast<double>(vmax));
            vmax = -999.0f;
        }
        if (r->wakeup_state == WAKENET_DETECTED) {
            static int64_t last_ms = 0;
            const int64_t now = esp_timer_get_time() / 1000;
            if (now - last_ms < 1500) continue;  // debounce (suppress back-to-back hits)
            last_ms = now;
            // Drop the mic before speaking so the speaker can take I2S. say_worker
            // synthesises (~1 s) before playRaw, which is when feed_task releases.
            g_speaking.store(true, std::memory_order_relaxed);
            stackchan::app::settings_sinks::say_kana("ぴこん");  // short beep-like kana; the on-device voice only speaks kana
            ESP_LOGI(kTag, "★★ WAKE WORD DETECTED (idx=%d) ★★", r->wake_word_index);
            if (g_state != nullptr) {
                // Listening face after a wake (the visible check from issue #4).
                g_state->request_face_overlay(
                    stackchan::avatar::Expression::Listening,
                    stackchan::avatar::ExpressionController::kDefaultOverlayHoldMs);
                g_state->set_balloon_text("Here", 1800);
            }
        }
    }
}

}  // namespace

void asr_probe_run(stackchan::app::SharedState& state) {
    g_state = &state;
    log_heap("before esp-sr");

    srmodel_list_t* models = esp_srmodel_init("model");
    if (models == nullptr || models->num <= 0) {
        ESP_LOGE(kTag, "esp_srmodel_init(\"model\") found no models (partition empty?)");
        return;
    }
    char* wn = esp_srmodel_filter(models, ESP_WN_PREFIX, nullptr);
    ESP_LOGI(kTag, "models=%d, wakenet=%s", models->num, wn ? wn : "(none)");
    if (wn == nullptr) {
        ESP_LOGE(kTag, "no wakenet model in partition");
        return;
    }

    afe_config_t* cfg = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (cfg == nullptr) {
        ESP_LOGE(kTag, "afe_config_init failed");
        return;
    }
    cfg->aec_init = false;   // speaker and mic share I2S exclusively, so no acoustic echo cancellation
    cfg->wakenet_mode = DET_MODE_90;  // high sensitivity (Normal)
    cfg->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;  // spare internal RAM; prefer PSRAM
    cfg->pcm_config.total_ch_num = 1;  // mono mic only
    cfg->pcm_config.mic_num = 1;
    cfg->pcm_config.ref_num = 0;

    g_afe = esp_afe_handle_from_config(cfg);
    g_afe_data = g_afe->create_from_config(cfg);
    afe_config_free(cfg);
    if (g_afe_data == nullptr) {
        ESP_LOGE(kTag, "AFE create_from_config failed");
        return;
    }

    log_heap("after AFE create");
    ESP_LOGI(kTag, "AFE: feed_chunk=%d ch=%d samp_rate=%d", g_afe->get_feed_chunksize(g_afe_data),
             g_afe->get_channel_num(g_afe_data), g_afe->get_samp_rate(g_afe_data));

    // Task stacks live in PSRAM so internal RAM stays with BLE, httpd, and Wi-Fi.
    // feed/detect do not touch flash (the WakeNet model is in PSRAM), so a PSRAM
    // stack is safe. The TCB stays in internal RAM (BSS).
    static StaticTask_t s_feed_tcb, s_det_tcb;
    constexpr int kFeedStack = 4096, kDetStack = 6144;
    auto* feed_stk = static_cast<StackType_t*>(heap_caps_malloc(kFeedStack, MALLOC_CAP_SPIRAM));
    auto* det_stk = static_cast<StackType_t*>(heap_caps_malloc(kDetStack, MALLOC_CAP_SPIRAM));
    if (feed_stk != nullptr && det_stk != nullptr) {
        xTaskCreateStaticPinnedToCore(feed_task, "asr_feed", kFeedStack, nullptr, 5, feed_stk,
                                      &s_feed_tcb, 0);
        xTaskCreateStaticPinnedToCore(detect_task, "asr_det", kDetStack, nullptr, 5, det_stk,
                                      &s_det_tcb, 1);
    } else {  // fall back to internal RAM if the PSRAM alloc fails
        xTaskCreatePinnedToCore(feed_task, "asr_feed", kFeedStack, nullptr, 5, nullptr, 0);
        xTaskCreatePinnedToCore(detect_task, "asr_det", kDetStack, nullptr, 5, nullptr, 1);
    }
    ESP_LOGI(kTag, "ASR probe running — say the WakeNet phrase");
}

#else   // !CONFIG_STACKCHAN_ASR_ENABLED

#include "shared_state.hpp"
void asr_probe_run(stackchan::app::SharedState&) {}

#endif
