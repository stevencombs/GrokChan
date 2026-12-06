# hts_engine (vendored)

Embedded-oriented fork of [hts_engine API](https://hts-engine.sourceforge.net/) 1.10.
License: Modified BSD (see [COPYING](COPYING)).
Copyright (c) 2001-2015 Nagoya Institute of Technology / 2001-2008 Tokyo Institute of Technology.

## Changes from upstream (hts_engine_API-1.10)

1. **double converted to float throughout** — the ESP32-S3 FPU is single-precision only.
   Mechanical conversion: `sed 's/\bdouble\b/float/g'`, and math calls replaced with
   `expf/logf/sqrtf/powf/cosf/sinf/fabsf/floorf/ceilf/atanf`. PDF data was already float32.
2. **Load-from-memory API** (marked with `stackchan:` comments)
   - `HTS_Engine_load_data()` / `HTS_ModelSet_load_data()` — load a flash-mmap'd
     .htsvoice image **without copying it**. The caller must keep the buffer alive
     until loading finishes (it is not needed after parsing; trees and PDFs are expanded on the heap).
   - `HTS_fopen_from_data_ref()` — a non-owning `HTS_File` view.
   - The `HTS_DATA` branch of `HTS_fopen_from_fp()` was changed from a copy to a view
     (saves a 1.4 MB temporary heap allocation at load time).
3. **`HTS_calloc` prefers PSRAM on `ESP_PLATFORM`** (`heap_caps_malloc(MALLOC_CAP_SPIRAM)`,
   falling back to internal RAM on failure).
4. The portaudio dependency is disabled with `AUDIO_PLAY_NONE` (`HTS_audio.c` is a stub).

Float-conversion accuracy is checked by the hts host tests under `components/jtts/test/host`
(output NRMSE against the double-precision CLI).
