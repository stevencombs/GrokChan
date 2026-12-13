// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0

#include "render_task.hpp"

#include <cstdio>
#include <string>

#include <esp_log.h>
#include <esp_psram.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "aora_face.hpp"
#include "avatar/avatar.hpp"
#include "framed_face.hpp"
#include "avatar/canvas.hpp"
#include "avatar/canvas_m5gfx.hpp"
#include "face_config.hpp"
#include "screens.hpp"

namespace stackchan::app {

namespace {

constexpr const char* kTag = "render";
// Frame pacing: the target period has the frame's own draw time deducted, so
// the face actually runs near the target instead of target-plus-draw-time.
// Early-exit paths (screen off / overlay) keep the relaxed cadence.
constexpr TickType_t kPeriodTicks = pdMS_TO_TICKS(33);
constexpr std::uint32_t kTargetFrameMs = 17; // ~60 fps when drawing fits

using avatar::RichCanvas;

// One-touch mute badge: a struck-through speaker glyph shown whenever
// speaker_muted is set, so the user can tell at a glance why the device is
// silent. Drawn in the top-left corner — on touch boards the same corner is
// the tap zone (device_ui::handle_tap) that toggles the flag, so the badge
// doubles as the "tap here to unmute" affordance.
// Battery glyph on the same row as the awake dot. `margin` is the gap
// from the right screen edge to the nub, matching the dot's gap from the
// left edge. The percent uses the built-in font, not the large caption font.
void draw_battery_at(RichCanvas& canvas, int pct, int x, int y) {
    constexpr int body_w = 24;
    constexpr int body_h = 12;
    constexpr int nub_w = 3;
    const std::uint16_t outline = canvas.color565(235, 235, 235);
    const std::uint16_t empty = canvas.color565(16, 16, 16);
    std::uint16_t fill = canvas.color565(80, 220, 120);
    int shown = pct;
    if (shown > 100)
        shown = 100;
    if (shown < 20)
        fill = canvas.color565(230, 80, 80);
    else if (shown < 40)
        fill = canvas.color565(235, 200, 90);

    canvas.fillRoundRect(x, y, body_w, body_h, 2, empty);
    canvas.drawRoundRect(x, y, body_w, body_h, 2, outline);
    canvas.fillRect(x + body_w, y + 3, nub_w, body_h - 6, outline);
    if (shown > 0) {
        int w = (body_w - 4) * shown / 100;
        if (w < 1)
            w = 1;
        canvas.fillRect(x + 2, y + 2, w, body_h - 4, fill);
    }
    if (pct >= 0) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "%d", shown);
        canvas.setFont(nullptr);
        canvas.setTextSize(1);
        canvas.setTextColor(outline);
        canvas.setTextDatum(lgfx::textdatum_t::middle_right);
        canvas.drawString(buf, x - 3, y + body_h / 2);
    }
}

void draw_battery(RichCanvas& canvas, int pct, int margin) {
    constexpr int body_w = 24;
    constexpr int nub_w = 3;
    const int x = canvas.width() - margin - body_w - nub_w;
    draw_battery_at(canvas, pct, x, 8);
}

// Solid red awake dot. Diameter matches the battery body so the centres
// share the battery's row. Left edge sits `margin` px in from the screen.
void draw_awake_dot(RichCanvas& canvas, int margin) {
    constexpr int d = 12;
    const int r = d / 2;
    const int cx = margin + r;
    const int cy = 8 + r;
    canvas.fillCircle(cx, cy, r, canvas.color565(220, 32, 32));
}

void draw_mute_badge(RichCanvas& canvas, int x, int y) {
    constexpr int w = 34, h = 16;
    const std::uint16_t white = canvas.color565(235, 235, 235);
    const std::uint16_t black = canvas.color565(0, 0, 0);
    const std::uint16_t red = canvas.color565(230, 110, 110);

    canvas.begin_group(x - 1, y - 1, w + 2, h + 2);
    canvas.fillRoundRect(x - 1, y - 1, w + 2, h + 2, 3, black);
    canvas.drawRoundRect(x - 1, y - 1, w + 2, h + 2, 3, red);
    // Speaker glyph: driver box + cone.
    canvas.fillRect(x + 5, y + 5, 4, 6, white);
    canvas.fillTriangle(x + 9, y + 8, x + 16, y + 1, x + 16, y + 15, white);
    // Diagonal red bar across the glyph (two triangles — the Canvas
    // abstraction has no thick-line primitive).
    canvas.fillTriangle(x + 20, y + 1, x + 24, y + 1, x + 32, y + 15, red);
    canvas.fillTriangle(x + 20, y + 1, x + 28, y + 15, x + 32, y + 15, red);
    canvas.end_group();
}

void render_task_entry(void* arg) {
    auto& args = *static_cast<RenderTaskArgs*>(arg);
    M5GFX& display = *args.display;
    SharedState* state = args.state;

    // The drawing strategy (= how the system reaches the panel) is owned here
    // (main), not by the avatar / on-device UI — they render through the
    // abstract Canvas. Chosen at runtime by PSRAM availability:
    //   - PSRAM present: BufferedCanvas — one full-screen sprite, pushed once.
    //   - PSRAM absent:  DirectCanvas   — draw to the panel + small scratch.
    // Both objects are cheap to construct (no buffer until used), so we hold
    // both and bind the base reference to the chosen one.
    // Canvas dims follow the display at runtime (CoreS3 = 320x240,
    // AtomS3R = 128x128) so the avatar / device-UI / balloon all adapt
    // without per-board ifdefs.
    const std::int32_t canvas_w = display.width();
    const std::int32_t canvas_h = display.height();
    avatar::BufferedCanvas buffered{display, args.circular_display};
    avatar::DirectCanvas direct{display, args.circular_display};
    avatar::RichCanvas* cv = nullptr;
    // PSRAM presence drives the buffered (full framebuffer) vs direct
    // (partial-update) canvas choice. When SPIRAM is disabled at compile
    // time (AtomS3 slim profile) esp_psram_get_size is removed from the
    // build, so guard the call out and force the direct path.
#if CONFIG_SPIRAM
    // The direct (unbuffered) path was measured at 10-16 fps but flickers constantly without double buffering,
    // so the buffered path is used. Faster frame structures (internal-RAM canvas / dirty rectangles) are not done yet.
    const bool has_psram = esp_psram_get_size() > 0;
#else
    const bool has_psram = false;
#endif
    if (has_psram && buffered.begin(canvas_w, canvas_h)) {
        cv = &buffered;
        ESP_LOGI(kTag, "PSRAM detected: buffered full-screen framebuffer (%dx%d)", static_cast<int>(canvas_w),
                 static_cast<int>(canvas_h));
    } else {
        direct.begin();
        cv = &direct;
        ESP_LOGI(kTag, "no PSRAM framebuffer: direct + partial-buffer rendering (%dx%d)", static_cast<int>(canvas_w),
                 static_cast<int>(canvas_h));
    }
    RichCanvas& canvas = *cv;

    avatar::Avatar avatar;
    // The embedded Grok DSL is the only face. Clearing an uploaded bytecode
    // override reverts the VM to that firmware default.

    std::int32_t last_mood = -1;
    std::int32_t last_voice = -1;
    std::uint32_t last_overlay_cmd = 0;
    std::uint32_t last_activity_seq = 0;
    std::uint32_t last_balloon_version = 0;
    std::uint32_t last_face_config_version = 0;
    std::uint32_t last_face_bytecode_version = 0;
    std::string balloon_scratch;
    bool balloon_pending = false;
    bool ui_was_active = false;
    bool last_muted = false;
    bool last_awake_icon = false;

    for (;;) {
        const std::uint32_t now_ms = static_cast<std::uint32_t>(esp_timer_get_time() / 1000);

        // Camera session: the sprite compose + panel push is the dominant
        // PSRAM bandwidth consumer, and the camera's EDMA writes its frame
        // into a PSRAM fb — running both concurrently tears the captured
        // image (bands of corrupt pixels; confirmed on hardware at RGB565's
        // 2 B/px rate). Freeze the face for the ~1.5 s session.
        if (state->i2c_quiesce.load(std::memory_order_acquire)) {
            ui_was_active = true; // full repaint when the session ends
            vTaskDelay(kPeriodTicks);
            continue;
        }

        // A full-screen overlay (SoftAP QR screen > per-board settings UI —
        // priority lives in screens::init) takes the panel over from the
        // avatar. Canvas-based overlays render lazily and report whether
        // they repainted (present only then); the AP screen paints the
        // panel directly (M5GFX::qrcode isn't in the Canvas abstraction)
        // and returns false so the stale canvas is never pushed over it.
        if (screens::overlay_active()) {
            if (screens::draw_overlay(canvas)) {
                canvas.end_frame();
            }
            ui_was_active = true; // force avatar full-repaint on exit
            vTaskDelay(kPeriodTicks);
            continue;
        }
        if (ui_was_active) {
            // Returning to the avatar — force a full repaint so the direct
            // strategy clears the whole panel (UI content) before redrawing.
            ui_was_active = false;
            avatar.request_full_repaint();
        }

        // Live face-tuning updates (BLE settings UI / boot-time NVS restore).
        // Parsing the JSON here keeps it off the BLE host task's small stack.
        const std::uint32_t face_config_version = args.state->face_config_version();
        if (face_config_version != last_face_config_version) {
            avatar.set_face_tuning(parse_face_tuning(args.state->snapshot_face_config()));
            last_face_config_version = face_config_version;
        }

        // Live face DSL bytecode swap. The HTTP / BLE upload sinks push the
        // raw .avbc into SharedState here (off the host task), and we apply it
        // — empty payload means "revert to firmware default".
        const std::uint32_t face_bc_version = args.state->face_bytecode_version();
        if (face_bc_version != last_face_bytecode_version) {
            auto bc = args.state->snapshot_face_bytecode();
            if (bc.empty()) {
                avatar.reset_face_bytecode();
            } else {
                avatar.load_face_bytecode(bc);
            }
            avatar.request_full_repaint();
            last_face_bytecode_version = face_bc_version;
        }

        // Mute badge appears/disappears with the flag; the direct (partial-
        // update) strategy never repaints untouched pixels, so force a full
        // repaint on each edge or the stale badge lingers after unmute.
        const bool muted_now = state->speaker.muted.load(std::memory_order_relaxed);
        if (muted_now != last_muted) {
            last_muted = muted_now;
            avatar.request_full_repaint();
        }
        const std::uint32_t awake_until = state->conv.awake_until_ms.load(std::memory_order_relaxed);
        const bool awake_icon = awake_until != 0 && static_cast<std::int32_t>(awake_until - now_ms) > 0;
        if (awake_icon != last_awake_icon) {
            last_awake_icon = awake_icon;
            avatar.request_full_repaint();
        }

        // Mood falls back automatically. The framed face holds a requested
        // look for a few seconds. Other panels keep the longer avatar hold.
        const bool framed = canvas_w == 320 && canvas_h == 240 && !args.circular_display;
        std::int32_t mood = args.state->face.expression.load(std::memory_order_relaxed);
        static std::uint32_t mood_set_ms = 0;
        const std::uint32_t mood_hold_ms = framed ? framed_face::kExpressionHoldMs : 45'000;
        if (mood != last_mood) {
            mood_set_ms = now_ms;
#if CONFIG_GROKCHAN_DIAG
            ESP_LOGI(kTag, "expression %d -> %d (hold %u ms)", last_mood, mood, static_cast<unsigned>(mood_hold_ms));
#endif
        } else if (mood != 0 && now_ms - mood_set_ms >= mood_hold_ms) {
            args.state->face.expression.store(0, std::memory_order_relaxed);
#if CONFIG_GROKCHAN_DIAG
            ESP_LOGI(kTag, "expression %d hold ended, back to neutral", mood);
#endif
            mood = 0;
        }
        if (mood != last_mood) {
            avatar.set_expression(static_cast<avatar::Expression>(mood));
            last_mood = mood;
        }
        const std::int32_t voice =
            static_cast<std::int32_t>(args.state->conv.voice_state.load(std::memory_order_relaxed));
        if (voice != last_voice) {
            avatar.set_voice_state(static_cast<avatar::VoiceState>(voice));
            last_voice = voice;
        }
        // One atomic word per overlay command: a concurrent writer can never
        // hand us the expression of one command and the hold of another.
        const std::uint32_t overlay_cmd = args.state->face.overlay_command.load(std::memory_order_acquire);
        if (overlay_cmd != last_overlay_cmd) {
            last_overlay_cmd = overlay_cmd;
            if ((overlay_cmd & app::SharedState::kOverlayValidBit) == 0) {
                avatar.clear_overlay();
            } else {
                const auto expr = static_cast<avatar::Expression>((overlay_cmd >> 15) & 0xFF);
                const auto hold = overlay_cmd & 0x7FFFu;
                avatar.set_overlay(expr, hold);
            }
        }
        const std::uint32_t activity_seq = args.state->face.activity_seq.load(std::memory_order_relaxed);
        const bool activity_edge = activity_seq != last_activity_seq;
        if (activity_edge) {
            last_activity_seq = activity_seq;
            avatar.note_activity();
        }
        const float mouth_open = args.state->face.mouth_open.load(std::memory_order_relaxed);
        avatar.set_mouth_open(mouth_open);
        avatar.set_gaze(args.state->face.gaze_target_h.load(std::memory_order_relaxed),
                        args.state->face.gaze_target_v.load(std::memory_order_relaxed));

        const std::uint32_t balloon_version = args.state->balloon_version();
        if (balloon_version != last_balloon_version) {
            if (args.state->balloon_visible()) {
                std::uint32_t hold_ms = 0;
                args.state->snapshot_balloon(balloon_scratch, hold_ms);
                avatar.set_balloon_text(balloon_scratch, hold_ms);
                balloon_pending = true;
            } else {
                avatar.clear_balloon();
                balloon_pending = false;
            }
            last_balloon_version = balloon_version;
        }

        // CoreS3 320×240 gets the retro bezel face. Other panels keep the
        // avatar VM. The PSRAM framebuffer is cleared every frame, so the
        // bezel is painted again with the visor; one sprite push, no flicker.
        const bool talking = static_cast<avatar::VoiceState>(voice) == avatar::VoiceState::Speaking;
        bool dance_happy = false;
        if ((overlay_cmd & app::SharedState::kOverlayValidBit) != 0) {
            const auto expr = static_cast<avatar::Expression>((overlay_cmd >> 15) & 0xFF);
            dance_happy = expr == avatar::Expression::Happy;
        }
        framed_face::Mood face_mood = framed_face::mood_from_expression(mood);
        if (face_mood == framed_face::Mood::None && dance_happy) {
            face_mood = framed_face::Mood::Happy;
        }
        static framed_face::Clock face_clock;
        const auto pose = face_clock.update(now_ms, mouth_open, talking, face_mood, activity_edge);

        // The bezel does not change with the mouth. Paint it when the HUD
        // changes and otherwise redraw only the visor, so syllables can
        // show up at about 30 fps. begin_frame() would clear the sprite.
        static bool bezel_ready = false;
        static int last_hud_bat = -2;
        static bool last_hud_awake = false;
        static bool last_hud_mute = false;
        const int hud_bat = state->battery.pct.load(std::memory_order_relaxed);
        const bool hud_awake = awake_icon;
        const bool hud_mute = state->speaker.muted.load(std::memory_order_relaxed);
        const bool hud_dirty =
            !bezel_ready || hud_bat != last_hud_bat || hud_awake != last_hud_awake || hud_mute != last_hud_mute;
        if (framed) {
            if (hud_dirty) {
                canvas.begin_frame(canvas.color565(0, 0, 0));
                framed_face::draw(canvas, pose, true);
                bezel_ready = true;
                last_hud_bat = hud_bat;
                last_hud_awake = hud_awake;
                last_hud_mute = hud_mute;
            } else {
                framed_face::draw_visor(canvas, pose);
            }
        } else {
            static float ring_buf[aora::kOutFloats];
            aora::compose(avatar.draw_context(), now_ms, ring_buf);
            avatar.set_eye_ring_buffer(ring_buf);
            avatar.tick(now_ms, canvas);
        }

        const int bat_pct = state->battery.pct.load(std::memory_order_relaxed);
        const bool gauge_shown = bat_pct >= 0;
        const bool muted = state->speaker.muted.load(std::memory_order_relaxed);
        if (framed) {
            if (gauge_shown) {
                draw_battery_at(canvas, bat_pct, 261, 16);
            }
            // Idle is orange. Awake or speaking turns it red. Drawn every
            // frame so a visor-only repaint cannot leave the old colour up.
            {
                const bool live = awake_icon || talking;
                canvas.fillCircle(28, 22, 8, canvas.color565(211, 182, 138));
                canvas.fillCircle(28, 22, 6,
                                  live ? canvas.color565(220, 32, 32) : canvas.color565(255, 148, 0));
            }
            // Bottom tan band, below the black lip (ends at y=204) and
            // inside the r=20 corner, so the badge stays on the bezel.
            if (muted) {
                draw_mute_badge(canvas, 36, 210);
            }
        } else {
            const int hud_margin =
                args.circular_display ? static_cast<int>(canvas_w * (1.0f - 0.70710678f) * 0.5f) + 4 : 8;
            if (gauge_shown) {
                draw_battery(canvas, bat_pct, hud_margin);
            }
            if (awake_icon) {
                draw_awake_dot(canvas, hud_margin);
            }
            if (muted) {
                const int inset =
                    args.circular_display ? static_cast<int>(canvas_w * (1.0f - 0.70710678f) * 0.5f) + 4 : 6;
                draw_mute_badge(canvas, inset, inset);
            }
        }

        canvas.end_frame();

        if (balloon_pending && avatar.is_balloon_done()) {
            balloon_pending = false;
            args.state->notify_balloon_complete();
        }

        // Deduct this frame's draw time from the target period. A full-screen
        // draw (~140 ms) overruns the budget every frame, and a 1-tick sleep
        // starves IDLE1 when another core-1 task is also busy: task_wdt then
        // barks every 5 s. Keep a 20 ms floor so IDLE always feeds the dog.
        {
            // Visor-only frames are small. A 4 ms floor still yields to IDLE
            // and leaves room for a 33 ms period. The 20 ms floor stays for
            // the full-face path, which used to overrun and starve the idle task.
            const TickType_t rest_floor = framed ? pdMS_TO_TICKS(4) : pdMS_TO_TICKS(20);
            const std::uint32_t target_ms = framed ? 33u : kTargetFrameMs;
            const std::uint32_t frame_end = static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
            const std::uint32_t spent = frame_end - now_ms;
            TickType_t rest = spent >= target_ms ? rest_floor : pdMS_TO_TICKS(target_ms - spent);
            if (rest < rest_floor) {
                rest = rest_floor;
            }
            vTaskDelay(rest);

            // Coarse FPS log every ~5 s so real-device rate is visible.
            static std::uint32_t fps_frames = 0;
            static std::uint32_t fps_window_start = 0;
            ++fps_frames;
            if (fps_window_start == 0) {
                fps_window_start = frame_end;
            } else if (frame_end - fps_window_start >= 5000) {
                ESP_LOGI(kTag, "render ~%u fps (draw %u ms this frame)",
                         static_cast<unsigned>(fps_frames * 1000u / (frame_end - fps_window_start)),
                         static_cast<unsigned>(spent));
                fps_frames = 0;
                fps_window_start = frame_end;
            }
        }
    }
}

} // namespace

void start_render_task(RenderTaskArgs& args) {
    xTaskCreatePinnedToCore(render_task_entry, "render", 8192, &args, 5, nullptr, 1);
}

} // namespace stackchan::app
