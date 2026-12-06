# hts_bench — harness for speeding up the HMM vocoder

A harness for trying MLSA vocoder optimizations without reflashing the device on every iteration.

## Usage

```sh
tools/hts_bench/run.sh <voice.htsvoice> <labels.lab>
```

It runs three checks at once:

1. **Correctness (host)**: build `components/hts_engine` for x86, generate a WAV, and report the spectral difference against a reference hash or reference WAV. Confirms the optimization did not change the numbers, by bits and by spectrum. SIMD can be simulated with host intrinsics on the same path (esp32s3 `madd.s` is equivalent to `a*b+c`).
2. **Instruction scheduling (S3 disassembly)**: compile with the xtensa-esp32s3 toolchain at `-O3 -ffast-math` and objdump `HTS_Vocoder_synthesize`. Check by eye whether `madd.s` dependency chains (stalls) got shorter. FPU instruction counts are included.
3. **Cycle measurement (device)**: the device log line `jtts-hmm: synth N ms` is the real number (QEMU cycle counts are not accurate, so they are not used). Flash once, separately from this harness, only when that measurement is needed.

## Background (2026-07-08)

- gprof: `HTS_Vocoder_synthesize` is 93.6% of synthesis time. It runs every sample at 48 kHz and decimates by 3 down to 16 kHz.
- (1) Cutting the rate (48 kHz to 16/24 kHz, with alpha warping) did **not** hold quality. Formant positions survive, but the envelope warps by about 4.7 dB and listening tests were unclear. A proper spectral resample (`sp2mgc`) would be transparent and is too heavy, so this was rejected.
- (2) Hide FPU latency in the inner MLSA loop. Per-sample MLSA stalls on a dependency chain (confirmed in the disassembly). `mlsadf2` calls `mlsafir` `PADEORDER` times on independent state, so those independent chains are interleaved to hide the stalls.
- Left out: fixed-point SIMD (PIE) was rejected in an earlier look. M-sequence noise is already cheap under `HTS_EMBEDDED`.
