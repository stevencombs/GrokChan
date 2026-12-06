// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
#include <algorithm>

#include "internal.hpp"

namespace stackchan::jtts::internal {

namespace {

// F0 contour parameters. An approximation of a Tokyo accent phrase: it rises
// at the start, declines gently through the phrase, and falls hard at the end.
// Without a dictionary the per-word accent nucleus is unknown, so only the
// phrase-level shape is applied. A flat F0 gives the ear no cue that a string
// of sounds is an utterance, and this shape alone makes it easier to follow.
constexpr float kRiseMs = 130.0f;       // length of the rise at the start of the phrase
constexpr float kRiseStart = 0.90f;     // scale at the start of the rise
constexpr float kPeak = 1.05f;          // scale at the peak of the rise
constexpr float kPreFall = 0.94f;       // scale where the final fall starts (end of the decline)
constexpr float kFallMs = 280.0f;       // the final fall takes this long, measured from the end
constexpr float kFallRatio = 0.78f;     // relative scale of the final fall (applied to kPreFall)

}  // namespace

ProsodyCurve::ProsodyCurve(float total_ms) : total_ms_(total_ms) {
    // Short utterances scale the regions: the rise is at most a quarter of
    // the total, the final fall at most half. Even a one-mora utterance gets
    // a rise-then-fall arch.
    rise_ms_ = std::min(kRiseMs, total_ms * 0.25f);
    fall_ms_ = std::min(kFallMs, total_ms * 0.50f);
    fall_start_ms_ = total_ms - fall_ms_;
}

float ProsodyCurve::at(float t_ms) const {
    if (total_ms_ <= 0.0f) return 1.0f;
    if (t_ms < rise_ms_) {
        float u = t_ms / rise_ms_;
        return kRiseStart + (kPeak - kRiseStart) * u;
    }
    if (t_ms <= fall_start_ms_) {
        float span = fall_start_ms_ - rise_ms_;
        float u = (span > 0.0f) ? (t_ms - rise_ms_) / span : 1.0f;
        return kPeak + (kPreFall - kPeak) * u;
    }
    float u = (t_ms - fall_start_ms_) / fall_ms_;
    if (u > 1.0f) u = 1.0f;
    return kPreFall * (1.0f - u * (1.0f - kFallRatio));
}

void apply_prosody(std::vector<Segment>& segs, const Options& /*opt*/) {
    if (segs.empty()) return;

    float total_ms = 0.0f;
    for (const auto& s : segs) total_ms += s.duration_ms;
    if (total_ms <= 0.0f) return;

    const ProsodyCurve curve(total_ms);
    float cursor_ms = 0.0f;
    for (auto& seg : segs) {
        const float seg_start = cursor_ms;
        const float seg_end = cursor_ms + seg.duration_ms;
        cursor_ms = seg_end;
        seg.start.f0_hz *= curve.at(seg_start);
        seg.end.f0_hz *= curve.at(seg_end);
    }
}

}  // namespace stackchan::jtts::internal
