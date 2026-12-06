// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "speaker_gain.hpp"
#include "test_support.hpp"

using stackchan::app::apply_playback_makeup;
using stackchan::app::kCores3PlaybackMakeup;
using stackchan::app::kCores3SpeakerBase;
using stackchan::app::master_from_percent;
using stackchan::app::soft_limit_sample;

int main() {
    // CoreS3: 100% is full master. The old base of 128 made 100 about −12 dB.
    CHECK(kCores3SpeakerBase == 255);
    CHECK(master_from_percent(kCores3SpeakerBase, 0) == 0);
    CHECK(master_from_percent(kCores3SpeakerBase, 100) == 255);
    CHECK(master_from_percent(kCores3SpeakerBase, 50) == 127);
    CHECK(master_from_percent(kCores3SpeakerBase, 200) == 255);
    CHECK(master_from_percent(kCores3SpeakerBase, 500) == 255);
    // Atom Echo stays on a half base: 200% is what reaches full master.
    CHECK(master_from_percent(128, 100) == 128);
    CHECK(master_from_percent(128, 200) == 255);

    // Quiet speech is doubled (+6 dB). A full-scale sample is soft-limited,
    // not slammed to ±32767.
    CHECK(kCores3PlaybackMakeup == 2.0f);
    CHECK(soft_limit_sample(1000, 1.0f) == 1000);
    CHECK(soft_limit_sample(1000, kCores3PlaybackMakeup) == 2000);
    const auto hot = soft_limit_sample(30000, kCores3PlaybackMakeup);
    CHECK(hot > 20000);
    CHECK(hot < 32767);
    const auto cold = soft_limit_sample(-30000, kCores3PlaybackMakeup);
    CHECK(cold < -20000);
    CHECK(cold > -32767);
    const auto full = soft_limit_sample(32767, kCores3PlaybackMakeup);
    CHECK(full > 28000);
    CHECK(full < 32767);

    std::int16_t src[4] = {1000, -1000, 32767, 0};
    std::int16_t dst[4] = {};
    apply_playback_makeup(dst, src, 4, kCores3PlaybackMakeup);
    CHECK(dst[0] == 2000);
    CHECK(dst[1] == -2000);
    CHECK(dst[2] == full);
    CHECK(dst[3] == 0);
    // gain 1 leaves the source alone, including the hottest sample.
    apply_playback_makeup(dst, src, 4, 1.0f);
    CHECK(dst[2] == 32767);

    return avtest::finish("speaker_gain");
}
