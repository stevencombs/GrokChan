// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "groki_motion/motion.hpp"
#include "test_support.hpp"

#include <cstdint>

using stackchan::groki_motion::happy_dance;
using stackchan::groki_motion::kHappyDanceCount;

int main() {
    const char* names[kHappyDanceCount] = {};
    for (std::uint32_t i = 0; i < kHappyDanceCount; ++i) {
        const auto dance = happy_dance(i);
        CHECK(dance.name != nullptr);
        CHECK(dance.steps != nullptr);
        CHECK(dance.count >= 3);
        CHECK(dance.total_ms >= 2000);
        CHECK(dance.total_ms <= 4500);
        names[i] = dance.name;

        std::uint32_t sum = 0;
        for (std::size_t s = 0; s < dance.count; ++s) {
            const auto& step = dance.steps[s];
            sum += step.hold_ms;
            CHECK(step.hold_ms >= 200);
            CHECK(step.hold_ms <= 600);
            CHECK(step.yaw_deg >= -35.0f);
            CHECK(step.yaw_deg <= 35.0f);
            CHECK(step.pitch_deg >= -10.0f);
            CHECK(step.pitch_deg <= 25.0f);
            CHECK(step.speed >= 100);
            CHECK(step.speed <= 1000);
        }
        CHECK(sum == dance.total_ms);
        CHECK(happy_dance(i + kHappyDanceCount).name == dance.name);
    }
    CHECK(names[0] != names[1]);
    CHECK(names[1] != names[2]);
    CHECK(names[0] != names[2]);

    return motiontest::finish("happy_dance");
}
