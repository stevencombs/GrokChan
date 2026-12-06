// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
//
// Persist and load the .htsvoice used by HMM synthesis (hts_engine).
// Storage is only a separate partition named "voice". Without that partition every write API
// returns an error; the standby OTA slot must never be used for voice storage.
// A header {magic "HVOX", size, CRC32} sits in front of the payload, which is
// esp_partition_mmap'd and passed to jtts::set_hmm_voice with no copy.
#pragma once

#include <cstdint>
#include <span>

namespace stackchan::app::hmm_voice {

// At boot: validate the voice partition, mmap it, and register it with jtts.
// Returns whether the load succeeded.
bool init();

// Validate a .htsvoice, write it to the partition, and load it immediately
// (HTTP upload). nullptr on success, otherwise a static error string.
const char* store(std::span<const std::uint8_t> data);

// Erase the stored voice and unload it.
const char* clear();

struct Status {
    bool loaded = false;             // registered with jtts
    std::uint32_t stored_bytes = 0;  // image size on the partition (0 = none)
    std::uint32_t capacity = 0;      // partition capacity (0 = no partition)
};
Status status();

}  // namespace stackchan::app::hmm_voice
