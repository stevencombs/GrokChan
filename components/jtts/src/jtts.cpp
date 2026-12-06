// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
#include "jtts/jtts.hpp"

#include <atomic>
#include <memory>
#include <vector>

#include "internal.hpp"
#include "jtts/jvox.hpp"

namespace stackchan::jtts {

namespace {
// Voice DB for the unit-selection engine. The caller of set_voice_db keeps
// the blob alive (keep one previous generation on a swap). The Db view is
// swapped with an atomic shared_ptr so a task mid-synthesis and an HTTP
// upload cannot follow a dangling pointer.
std::atomic<std::shared_ptr<const jvox::Db>> g_voice_db;
}  // namespace

bool set_voice_db(std::span<const std::uint8_t> jvox_blob)
{
    if (jvox_blob.empty()) {
        g_voice_db.store(nullptr);
        return true;
    }
    auto db = jvox::Db::parse(jvox_blob);
    if (!db) return false;
    g_voice_db.store(std::make_shared<const jvox::Db>(*db));
    return true;
}

std::uint16_t voice_db_units()
{
    auto db = g_voice_db.load();
    return db ? db->unit_count() : 0;
}

const char* to_string(Error e) {
    switch (e) {
        case Error::InvalidKana: return "InvalidKana";
        case Error::OutOfMemory: return "OutOfMemory";
    }
    return "Unknown";
}

namespace {

Options resolve_defaults(Options opt) {
    if (opt.f0_hz <= 0.0f) {
        opt.f0_hz = (opt.voice == Voice::Female) ? 210.0f : 130.0f;
    }
    if (opt.formant_scale <= 0.0f) {
        opt.formant_scale = (opt.voice == Voice::Female) ? 1.17f : 1.0f;
    }
    return opt;
}

void apply_formant_scale(std::vector<internal::Segment>& segs, float scale) {
    if (scale == 1.0f) return;
    auto scale_frame = [scale](internal::FormantFrame& f) {
        f.f1 *= scale;
        f.f2 *= scale;
        f.f3 *= scale;
        f.bw1 *= scale;
        f.bw2 *= scale;
        f.bw3 *= scale;
        // Scale the nasal zero with vocal-tract length too. The V2 nasal pole
        // is scaled by the same ratio in the renderer, and if this zero is not
        // scaled with it the nasal=0 cancellation breaks.
        f.nasal_zero_hz *= scale;
    };
    for (auto& s : segs) {
        scale_frame(s.start);
        scale_frame(s.end);
    }
}

}  // namespace

tl::expected<void, Error> synthesize(std::u32string_view kana,
                                     std::vector<std::int16_t>& out, const Options& opt_in) {
    out.clear();
    Options opt = resolve_defaults(opt_in);

    // HMM engine: if a voice is loaded it wins (best quality).
    // Accent marks (' and /) are interpreted only by HMM. The other engines
    // have parse_kana skip them.
    if (opt.engine == Engine::Auto || opt.engine == Engine::Hmm) {
        if (internal::render_hmm(kana, out, opt)) {
            return {};
        }
    }

    std::vector<Mora> moras;
    if (!internal::parse_kana(kana, moras)) {
        return tl::make_unexpected(Error::InvalidKana);
    }
    internal::apply_devoicing(moras);

    // Unit selection: if the DB is loaded and every needed unit is present,
    // render_units fills out and returns true. A missing unit, no DB, or a
    // sample-rate mismatch falls through to formant synthesis.
    if (opt.engine != Engine::Formant) {
        auto db = g_voice_db.load();
        if (db && db->sample_rate() == opt.sample_rate_hz &&
            internal::render_units(moras, *db, out, opt)) {
            return {};
        }
    }

    std::vector<internal::Segment> segs;
    internal::build_segments(moras, segs, opt);
    if (segs.empty()) {
        return tl::make_unexpected(Error::InvalidKana);
    }
    apply_formant_scale(segs, opt.formant_scale);
    internal::apply_prosody(segs, opt);

    std::size_t estimated_samples = 0;
    for (const auto& s : segs) {
        estimated_samples += static_cast<std::size_t>(s.duration_ms * 0.001f * opt.sample_rate_hz) + 16;
    }
    out.reserve(estimated_samples);

    internal::render_segments(segs, out, opt);
    return {};
}

}  // namespace stackchan::jtts
