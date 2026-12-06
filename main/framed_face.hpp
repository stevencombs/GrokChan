// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstdint>

namespace stackchan::avatar {
class RichCanvas;
}

namespace stackchan::app::framed_face {

// Poses for the CoreS3 retro bezel face. Talk-closed is drawn like neutral.
enum class Pose : std::uint8_t {
    Neutral = 0,
    BlinkHalf,
    Blink,
    TalkClosed,
    TalkMid,
    TalkOpen,
    Happy,
    Sleepy,
    Sad,
    Angry,
    Surprised,
    Doubt,
};

// A requested look. None leaves blinking, talking, and the idle sleepy timer
// in charge. Values match avatar::Expression where a face is drawn for it.
enum class Mood : std::uint8_t {
    None = 0,
    Happy,
    Sad,
    Angry,
    Surprised,
    Doubt,
    Sleepy,
};

// How long a requested look stays up before the face returns to neutral.
inline constexpr std::uint32_t kExpressionHoldMs = 6000;

inline Mood mood_from_expression(int expression) noexcept {
    switch (expression) {
    case 1:  // Happy
    case 8:  // Excited
    case 13: // Affection
        return Mood::Happy;
    case 2: // Sad
        return Mood::Sad;
    case 3: // Angry
        return Mood::Angry;
    case 11: // Surprised
    case 12: // Dizzy
        return Mood::Surprised;
    case 4:  // Doubt
    case 7:  // Thinking
    case 9:  // Curious
    case 10: // Confused
        return Mood::Doubt;
    case 5:  // Sleepy
    case 14: // Bored
        return Mood::Sleepy;
    default:
        return Mood::None;
    }
}

enum class BlinkPhase : std::uint8_t { None = 0, Half, Closed };

// Awake blink: half 50 ms, closed 120 ms, half 50 ms.
// Sleepy blink: half 120 ms, closed 400 ms, half 200 ms.
inline BlinkPhase blink_phase(std::uint32_t elapsed_ms, bool sleepy) noexcept {
    if (sleepy) {
        if (elapsed_ms < 120)
            return BlinkPhase::Half;
        if (elapsed_ms < 520)
            return BlinkPhase::Closed;
        if (elapsed_ms < 720)
            return BlinkPhase::Half;
        return BlinkPhase::None;
    }
    if (elapsed_ms < 50)
        return BlinkPhase::Half;
    if (elapsed_ms < 170)
        return BlinkPhase::Closed;
    if (elapsed_ms < 220)
        return BlinkPhase::Half;
    return BlinkPhase::None;
}

inline constexpr std::uint32_t blink_length_ms(bool sleepy) noexcept {
    return sleepy ? 720u : 220u;
}

// mouth_open 0..1 while speaking: closed / mid / open.
inline Pose talk_pose(float mouth_open) noexcept {
    if (mouth_open < 0.33f)
        return Pose::TalkClosed;
    if (mouth_open < 0.66f)
        return Pose::TalkMid;
    return Pose::TalkOpen;
}

inline Pose pose_for_mood(Mood mood) noexcept {
    switch (mood) {
    case Mood::Happy:
        return Pose::Happy;
    case Mood::Sad:
        return Pose::Sad;
    case Mood::Angry:
        return Pose::Angry;
    case Mood::Surprised:
        return Pose::Surprised;
    case Mood::Doubt:
        return Pose::Doubt;
    case Mood::Sleepy:
        return Pose::Sleepy;
    case Mood::None:
        return Pose::Neutral;
    }
    return Pose::Neutral;
}

inline Pose pose_for(bool talking, float mouth_open, Mood mood, bool sleepy, BlinkPhase blink) noexcept {
    if (mood != Mood::None)
        return pose_for_mood(mood);
    if (talking || mouth_open >= 0.33f)
        return talk_pose(mouth_open);
    if (blink == BlinkPhase::Half)
        return Pose::BlinkHalf;
    if (blink == BlinkPhase::Closed)
        return Pose::Blink;
    if (sleepy)
        return Pose::Sleepy;
    return Pose::Neutral;
}

// Idle long enough to droop. Middle of the 30–45 s window.
inline constexpr std::uint32_t kSleepyAfterMs = 40000;
inline constexpr std::uint32_t kBlinkMinMs = 2500;
inline constexpr std::uint32_t kBlinkSpanMs = 3501; // 2500..6000 inclusive

void draw_bezel(avatar::RichCanvas& canvas);
void draw_visor(avatar::RichCanvas& canvas, Pose pose);
// `bezel` paints the housing. Pass false to repaint only the visor.
void draw(avatar::RichCanvas& canvas, Pose pose, bool bezel);

class Clock {
public:
    Pose update(std::uint32_t now_ms, float mouth_open, bool talking, Mood mood, bool activity) noexcept {
        if (!started_) {
            started_ = true;
            last_active_ms_ = now_ms;
            blink_at_ms_ = now_ms + kBlinkMinMs;
        }
        if (activity || talking || mood != Mood::None || mouth_open >= 0.33f) {
            last_active_ms_ = now_ms;
        }
        const bool sleepy = mood == Mood::None && !talking && mouth_open < 0.33f &&
                            static_cast<std::uint32_t>(now_ms - last_active_ms_) >= kSleepyAfterMs;

        BlinkPhase phase = BlinkPhase::None;
        if (blinking_) {
            phase = blink_phase(now_ms - blink_origin_ms_, sleepy_blink_);
            if (phase == BlinkPhase::None) {
                blinking_ = false;
                blink_at_ms_ = now_ms + next_gap();
            }
        } else if (mood == Mood::None && !talking && mouth_open < 0.33f &&
                   static_cast<std::int32_t>(now_ms - blink_at_ms_) >= 0) {
            blinking_ = true;
            sleepy_blink_ = sleepy;
            blink_origin_ms_ = now_ms;
            phase = BlinkPhase::Half;
        }
        return pose_for(talking, mouth_open, mood, sleepy, phase);
    }

private:
    std::uint32_t next_gap() noexcept {
        rng_ = rng_ * 1664525u + 1013904223u;
        return kBlinkMinMs + (rng_ % kBlinkSpanMs);
    }

    bool started_{false};
    bool blinking_{false};
    bool sleepy_blink_{false};
    std::uint32_t last_active_ms_{0};
    std::uint32_t blink_at_ms_{0};
    std::uint32_t blink_origin_ms_{0};
    std::uint32_t rng_{0xA5A5u};
};

} // namespace stackchan::app::framed_face
