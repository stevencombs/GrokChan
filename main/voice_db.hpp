// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
//
// Persist and load the unit-selection TTS voice DB (.jvox).
// Stored in NVS on the "storage" partition (shared with avatar_vm, namespace
// "jvox"). The blob is kept as received (usually ADPCM, about 230 KB, under
// the 508 KB NVS blob cap). On load it is expanded into PSRAM and passed to
// jtts::set_voice_db. Boards without PSRAM (AtomS3) cannot allocate the
// buffer, so unit selection is unused and jtts falls back to formant synthesis.
#pragma once

#include <cstdint>
#include <span>

namespace stackchan::app::voice_db {

// At boot: read the DB from NVS, expand it, and register it with jtts.
// Returns the number of units loaded (0 = no DB, or load failed).
std::uint16_t init();

// Validate a DB, save it to NVS, and load it immediately (HTTP upload).
// data is a .jvox blob (ADPCM or raw). nullptr on success, otherwise a
// static error string suitable for an HTTP response.
const char* store(std::span<const std::uint8_t> data);

// Delete the stored DB and unload it.
const char* clear();

struct Status {
    bool loaded = false;          // registered with jtts
    std::uint16_t units = 0;      // units currently loaded
    std::uint32_t stored_bytes = 0;  // blob size in NVS (0 = none)
};
Status status();

}  // namespace stackchan::app::voice_db
