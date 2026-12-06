// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "jtts/phoneme.hpp"

// .jvox — packed mora PCM plus pitch marks (the voice DB for unit selection
// and the TD-PSOLA engine). Produced by tools/jvox/pack_jvox.py.
//
//   offset  size  field
//   0       4     magic "JVOX"
//   4       1     version (= 1)
//   5       1     codec (0 = i16 LE PCM / 1 = IMA-ADPCM 4-bit — see below)
//   6       2     sample_rate (u16 LE)
//   8       2     unit_count (u16 LE)
//   10      2     reserved (0)
//   12      16*N  UnitRec array (below; keys need not be sorted)
//   ...     4     marks_total (u32 LE)
//   ...     2*M   marks: every unit's pitch marks, concatenated in unit order
//                 (each value is a sample offset from the start of that unit)
//   ...     2*P   pcm: i16 samples concatenated in unit order
//
//   UnitRec (16 B):
//     u16 key            (unit_key() / kMoraicNKey)
//     u16 mark_count
//     u32 pcm_off        (sample index from the start of the pcm block)
//     u32 pcm_len        (number of samples)
//     u16 steady_start   (sample where the vowel steady-state starts, from the unit start)
//     u16 orig_f0_dhz    (recorded average F0 times 10)
//
// codec = 1 (IMA-ADPCM): the pcm block is replaced by a u32 sample_count plus
// a nibble stream (low nibble first, one stream starting at predictor=0 and
// index=0). That is the transfer and storage form that fits in flash (the NVS
// blob cap is 508 KB). decode_adpcm() expands it to raw codec=0 before
// Db::parse().
//
// New versions and codecs are append-only (do not change the meaning of existing fields).

namespace stackchan::jtts::jvox {

// Unit key for a CV mora. It depends on the Consonant and Vowel enum values,
// and that enum is append-only (kana_table uses it), so existing keys stay stable.
constexpr std::uint16_t unit_key(Consonant c, Vowel v, bool palatalized) {
    return static_cast<std::uint16_t>((static_cast<unsigned>(c) << 8) |
                                      (static_cast<unsigned>(v) << 1) |
                                      (palatalized ? 1u : 0u));
}
constexpr std::uint16_t unit_key(const Mora& m) {
    return unit_key(m.c, m.v, m.palatalized);
}
// Special key for the moraic nasal (ん).
inline constexpr std::uint16_t kMoraicNKey = 0xFFFE;

struct UnitView {
    std::span<const std::int16_t> pcm;      // i16 LE (must be aligned; see Db below)
    std::span<const std::uint16_t> marks;   // sample offsets from the start of the unit
    std::uint16_t steady_start = 0;
    float orig_f0_hz = 0.0f;
};

// Read-only view. The caller keeps the blob alive (flash mmap or PSRAM).
// The blob must start on a 2-byte boundary (pcm and marks are reinterpreted).
class Db {
public:
    // Parse and range-check every record. On failure the optional is empty.
    static std::optional<Db> parse(std::span<const std::uint8_t> blob);

    std::uint32_t sample_rate() const { return sample_rate_; }
    std::uint16_t unit_count() const { return unit_count_; }

    // The unit for key, or nullopt if it is missing.
    std::optional<UnitView> find(std::uint16_t key) const;

private:
    std::span<const std::uint8_t> blob_;
    std::uint32_t sample_rate_ = 0;
    std::uint16_t unit_count_ = 0;
    const std::uint8_t* units_ = nullptr;      // start of the UnitRec array
    const std::uint16_t* marks_ = nullptr;     // start of the marks block
    std::uint32_t marks_total_ = 0;
    const std::int16_t* pcm_ = nullptr;        // start of the pcm block
    std::uint32_t pcm_total_ = 0;
};

// --- Expand ADPCM (codec=1) -------------------------------------------------

// True when the blob is codec=1 (also checks magic and version).
bool is_adpcm(std::span<const std::uint8_t> blob);

// Byte size after expansion to codec=0. 0 if the blob is invalid.
std::size_t decoded_size(std::span<const std::uint8_t> blob);

// Expand a codec=1 blob into a codec=0 blob. out.size() must be exactly
// decoded_size() (the caller allocates it, for example in PSRAM). True on success.
bool decode_adpcm(std::span<const std::uint8_t> blob, std::span<std::uint8_t> out);

}  // namespace stackchan::jtts::jvox
