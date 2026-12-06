// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "framed_face.hpp"
#include "test_support.hpp"

using stackchan::app::framed_face::blink_phase;
using stackchan::app::framed_face::BlinkPhase;
using stackchan::app::framed_face::Clock;
using stackchan::app::framed_face::kExpressionHoldMs;
using stackchan::app::framed_face::kSleepyAfterMs;
using stackchan::app::framed_face::Mood;
using stackchan::app::framed_face::mood_from_expression;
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

    CHECK(pose_for(true, 0.0f, Mood::None, true, BlinkPhase::Closed) == Pose::TalkClosed);
    CHECK(pose_for(false, 0.5f, Mood::None, false, BlinkPhase::None) == Pose::TalkMid);
    CHECK(pose_for(true, 0.8f, Mood::Sad, false, BlinkPhase::None) == Pose::Sad);
    CHECK(pose_for(false, 0.0f, Mood::Happy, false, BlinkPhase::None) == Pose::Happy);
    CHECK(pose_for(false, 0.0f, Mood::Angry, false, BlinkPhase::None) == Pose::Angry);
    CHECK(pose_for(false, 0.0f, Mood::Surprised, false, BlinkPhase::None) == Pose::Surprised);
    CHECK(pose_for(false, 0.0f, Mood::Doubt, false, BlinkPhase::None) == Pose::Doubt);
    CHECK(pose_for(false, 0.0f, Mood::None, true, BlinkPhase::None) == Pose::Sleepy);
    CHECK(pose_for(false, 0.0f, Mood::None, false, BlinkPhase::Half) == Pose::BlinkHalf);
    CHECK(pose_for(false, 0.0f, Mood::None, false, BlinkPhase::Closed) == Pose::Blink);
    CHECK(pose_for(false, 0.0f, Mood::None, false, BlinkPhase::None) == Pose::Neutral);

    CHECK(mood_from_expression(0) == Mood::None);
    CHECK(mood_from_expression(2) == Mood::Sad);
    CHECK(mood_from_expression(3) == Mood::Angry);
    CHECK(mood_from_expression(4) == Mood::Doubt);
    CHECK(mood_from_expression(10) == Mood::Doubt);
    CHECK(mood_from_expression(11) == Mood::Surprised);
    CHECK(mood_from_expression(5) == Mood::Sleepy);
    CHECK(kExpressionHoldMs == 6000);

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
    CHECK(idle.update(0, 0.0f, false, Mood::None, false) == Pose::Neutral);
    CHECK(idle.update(2499, 0.0f, false, Mood::None, false) == Pose::Neutral);
    // The first blink is due at 2500 ms, so the sleepy threshold starts a slow blink.
    CHECK(idle.update(kSleepyAfterMs, 0.0f, false, Mood::None, false) == Pose::BlinkHalf);
    CHECK(idle.update(kSleepyAfterMs + 720, 0.0f, false, Mood::None, false) == Pose::Sleepy);

    Clock talk;
    CHECK(talk.update(5000, 0.8f, true, Mood::None, true) == Pose::TalkOpen);
    Clock dance;
    CHECK(dance.update(6000, 0.0f, false, Mood::Happy, true) == Pose::Happy);
    Clock sad;
    CHECK(sad.update(1000, 0.9f, true, Mood::Sad, true) == Pose::Sad);

    return avtest::finish("framed_face");
}
