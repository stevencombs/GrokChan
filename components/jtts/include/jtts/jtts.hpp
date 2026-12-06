// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <tl/expected.hpp>

namespace stackchan::jtts {

enum class Voice : std::uint8_t {
    Male,    // adult male (F0 about 130 Hz, formants at 1x)
    Female,  // adult female (F0 about 210 Hz, formants raised about 17%)
};

// Synthesis variant inside the formant engine.
//   V2      — glottal-pulse excitation plus a cascade vocal tract (default since a14bd75)
//   Classic — impulse train plus three parallel band-pass filters (the older
//             implementation; pick it when you want the buzzy robot voice)
// This axis is independent of the unit-selection engine (the Engine axis;
// see docs/jtts-unit-tts-research.md).
enum class SynthVariant : std::uint8_t {
    V2 = 0,
    Classic = 1,
};

// Which synthesis engine to use. SynthVariant is a timbre choice inside the
// formant engine; this is the engine itself.
//   Auto    — Hmm if an HMM voice is loaded (set_hmm_voice), else Unit if a
//             voice DB is loaded (set_voice_db), else Formant
//   Formant — always formant synthesis
//   Unit    — unit selection (TD-PSOLA). Falls back to Formant if the DB is
//             missing or a needed unit is absent
//   Hmm     — HMM synthesis (hts_engine). If the voice is not loaded, falls
//             back Unit then Formant
enum class Engine : std::uint8_t {
    Auto = 0,
    Formant = 1,
    Unit = 2,
    Hmm = 3,
};

struct Options {
    std::uint32_t sample_rate_hz = 16000;
    Voice voice = Voice::Male;
    // 0 uses the voice default. Any other value overrides it.
    float f0_hz = 0.0f;
    float formant_scale = 0.0f;
    float mora_ms = 110.0f;
    float gain = 0.6f;

    // ----- Timbre -----
    // How much noise is mixed into the voiced source. 0 = pure voice, 1 = breath only.
    float breathiness = 0.0f;
    // Overall scale of the voiced part. 0 is a whisper (use with breathiness=1).
    float voicing_mul = 1.0f;
    // Overall scale of the voiceless (frication) part.
    float frication_mul = 1.0f;
    // F0 vibrato (0 = off). rate is the LFO frequency in Hz, depth is in
    // cents (100 cents = 1 semitone). A shaky older voice wants rate about
    // 4-5 and depth about 30-50.
    float vibrato_rate_hz = 0.0f;
    float vibrato_cents = 0.0f;

    // ----- Softness (V2 only; Classic ignores these) -----
    // Glottal open quotient. Higher means a weaker closure, less highs, and
    // a softer voice. 0.35-0.85, default 0.56 (the previous sound).
    float glottal_oq = 0.56f;
    // Spectral tilt: extra attenuation at 3 kHz in dB (one-pole low-pass). 0 = off.
    // A softer voice wants 6-12. This is the TL parameter of a Klatt synthesizer.
    float tilt_db = 0.0f;
    // Formant bandwidth scale. Higher dulls the resonance peaks and cuts the
    // metallic ring. 0.7-2.0, default 1.0. Classic honours this too.
    float bw_scale = 1.0f;
    // Synthesis variant. Default V2.
    SynthVariant synth = SynthVariant::V2;
    // Engine choice. Default Auto (HMM voice, then voice DB, then formant).
    Engine engine = Engine::Auto;

    // ----- HMM engine only -----
    // Pitch shift in semitones, relative to the voice default (positive is higher).
    float hmm_half_tone = 0.0f;
};

enum class Error {
    InvalidKana,
    OutOfMemory,
};

const char* to_string(Error e);

tl::expected<void, Error> synthesize(std::u32string_view kana,
                                     std::vector<std::int16_t>& out,
                                     const Options& opt = {});

// Register the voice DB for the unit-selection engine (.jvox, raw codec=0).
// The caller keeps the blob alive (PSRAM buffer or a flash mmap). A parse
// failure returns false and leaves the DB unloaded. An empty span unloads it.
// Not thread-safe: the caller must serialise a swap that happens mid-utterance.
bool set_voice_db(std::span<const std::uint8_t> jvox_blob);

// Number of units in the loaded DB (0 if none is loaded).
std::uint16_t voice_db_units();

// Register a .htsvoice image for the HMM engine. The caller keeps the blob
// alive (flash mmap or PSRAM). After a successful load the parsed structure
// lives on the heap, but keep the blob alive for a later reload. An empty
// span unloads it. A parse failure returns false and leaves it unloaded.
// Not thread-safe. Always returns false when CONFIG_JTTS_ENABLE_HMM is off.
bool set_hmm_voice(std::span<const std::uint8_t> htsvoice);

// True when an HMM voice is loaded.
bool hmm_voice_loaded();

}  // namespace stackchan::jtts
