// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "framed_face.hpp"
#include "test_support.hpp"

using stackchan::app::framed_face::blink_phase;
using stackchan::app::framed_face::BlinkPhase;
using stackchan::app::framed_face::Clock;
using stackchan::app::framed_face::kSleepyAfterMs;
using stackchan::app::framed_face::Pose;
using stackchan::app::framed_face::pose_for;
using stackchan::app::framed_face::talk_pose;

int main() {
    CHECK(talk_pose(0.0f) == Pose::TalkClosed);
    CHECK(talk_pose(0.32f) == Pose::TalkClosed);
    CHECK(talk_pose(0.33f) == Pose::TalkMid);
    CHECK(talk_pose(0.65f) == Pose::TalkMid);
    CHECK(talk_pose(0.66f) == Pose::TalkOpen);
    CHECK(talk_pose(1.0f) == Pose::TalkOpen);

    CHECK(pose_for(true, 0.0f, true, true, BlinkPhase::Closed) == Pose::TalkClosed);
    CHECK(pose_for(false, 0.5f, true, false, BlinkPhase::None) == Pose::TalkMid);
    CHECK(pose_for(false, 0.0f, true, false, BlinkPhase::None) == Pose::Happy);
    CHECK(pose_for(false, 0.0f, false, true, BlinkPhase::None) == Pose::Sleepy);
    CHECK(pose_for(false, 0.0f, false, false, BlinkPhase::Half) == Pose::BlinkHalf);
    CHECK(pose_for(false, 0.0f, false, false, BlinkPhase::Closed) == Pose::Blink);
    CHECK(pose_for(false, 0.0f, false, false, BlinkPhase::None) == Pose::Neutral);

    CHECK(blink_phase(0, false) == BlinkPhase::Half);
    CHECK(blink_phase(50, false) == BlinkPhase::Closed);
    CHECK(blink_phase(169, false) == BlinkPhase::Closed);
    CHECK(blink_phase(170, false) == BlinkPhase::Half);
    CHECK(blink_phase(220, false) == BlinkPhase::None);
    CHECK(blink_phase(0, true) == BlinkPhase::Half);
    CHECK(blink_phase(120, true) == BlinkPhase::Closed);
    CHECK(blink_phase(520, true) == BlinkPhase::Half);
    CHECK(blink_phase(720, true) == BlinkPhase::None);

    Clock idle;
    CHECK(idle.update(0, 0.0f, false, false, false) == Pose::Neutral);
    CHECK(idle.update(2499, 0.0f, false, false, false) == Pose::Neutral);
    // The first blink is due at 2500 ms, so the sleepy threshold starts a slow blink.
    CHECK(idle.update(kSleepyAfterMs, 0.0f, false, false, false) == Pose::BlinkHalf);
    CHECK(idle.update(kSleepyAfterMs + 720, 0.0f, false, false, false) == Pose::Sleepy);

    Clock talk;
    CHECK(talk.update(5000, 0.8f, true, false, true) == Pose::TalkOpen);
    Clock dance;
    CHECK(dance.update(6000, 0.0f, false, true, true) == Pose::Happy);

    return avtest::finish("framed_face");
}
