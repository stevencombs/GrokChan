<!--
SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
SPDX-License-Identifier: BSL-1.0
-->

# Known issues

Issues found while working on stackchan-idf: still under investigation, unresolved, or known bugs. Each entry is **symptom, how to reproduce, likely cause, current workaround, possible root fix**.

---

## 1. Periodic reboot from an lgfx I2C mutex race (long-run reboot)

**Symptom**: after tens of minutes of continuous running, an assert in `xTaskPriorityDisinherit` starts a reboot loop.

**History**:
- 2026-06: frequent while investigating AXP2101 / LEDs on an M5-base CoreS3.
  Happened with led_task (30 Hz on core 1) and conversation_task (Gemini Live on core 0) running together.

**How to reproduce**:
1. Boot an M5-base CoreS3 (M5 Stack-chan base, with the PY32 LED strip).
2. Start a conversation on the Gemini Live or OpenAI Realtime backend (continuous I2S).
3. Keep led_task busy (mode Solid, Breath, Rainbow, and so on).
4. Run continuously for about **10 to 40 minutes**, then it panics.

**Stack trace** (one example, at `gemini-live: audio send seq=51701`):
```
assert failed: xTaskPriorityDisinherit tasks.c:5147
              (pxTCB == pxCurrentTCBs[ xPortGetCoreID() ])

Backtrace:
  panic_abort                  esp_system/panic.c:469
  esp_system_abort             esp_system/port/esp_system_chip.c:87
  __assert_func                newlib/assert.c:80
  xTaskPriorityDisinherit      FreeRTOS-Kernel/tasks.c:5147
  prvCopyDataToQueue           FreeRTOS-Kernel/queue.c:2469
  xQueueGenericSend            FreeRTOS-Kernel/queue.c:964
  lgfx::v1::i2c::i2c_context_t::unlock()
                               M5GFX/.../common.cpp:1037
  i2c_wait                     M5GFX/.../common.cpp:1311
  lgfx::v1::i2c::endTransaction()
                               M5GFX/.../common.cpp:1689
  lgfx::v1::i2c::transactionWriteRead()
                               M5GFX/.../common.cpp:1840
  lgfx::v1::i2c::readRegister8()
                               M5GFX/.../common.cpp:1846
  m5::I2C_Class::readRegister8()
                               M5Unified/.../I2C_Class.cpp:87
  stackchan::board::Py32Expander::refresh_leds()
                               components/board/io_expander_py32.cpp:148
  stackchan::board::LedStrip::show()
                               components/board/led_strip.cpp:49
  stackchan::app::(anonymous namespace)::led_task_entry()
                               main/led_task.cpp:117
```

**Likely cause**: lgfx's `i2c_context_t` takes and gives a mutex with `xSemaphoreTake` and `xSemaphoreGive`, but the ESP-IDF priority-inheritance assert requires that **the task that took the mutex and the task that gave it are the same task, and that task is the one currently running**. In this firmware:
- led_task: core 1, priority 2, hits `m5::In_I2C` at 30 Hz (3 transactions per frame: `read REG_LED_CFG`, `write count`, `write refresh-bit`)
- conversation_task: core 0, does not touch `m5::In_I2C` directly, but drives I2S and receives WebSocket traffic nearby (high CPU and interrupts)
- render_task, servo_task, the battery monitor, and others also touch `In_I2C` from time to time

During a long run, a scheduling corner case splits a take/give pair across tasks and the assert fires. This looks like a limit of lgfx upstream's I2C locking.

**Workaround** (already in the tree): option (D) — drop the read-modify-write in `Py32Expander::refresh_leds()`
- `Py32Expander` keeps `last_count_`, and `set_led_count()` caches the last count written.
  `refresh_leds()` becomes a single write of `last_count_ | bit6`, so each frame goes from 3 I2C transactions to **2** (RAM burst plus the CFG write).
- Implementation: `refresh_leds()` in [components/board/io_expander_py32.cpp](../components/board/io_expander_py32.cpp) and the `last_count_` member in [components/board/include/board/io_expander_py32.hpp](../components/board/include/board/io_expander_py32.hpp).

**What was observed** (2026-06-06):
- A continuous gemini-live session (I2S and WebSocket fully loaded on core 0) plus led_task at 30 Hz on core 1 ran for **1 hour** with no panic, assert, or reboot.
- The same conditions used to hit `xTaskPriorityDisinherit` in 10 to 40 minutes.
- Clearing one hour is a strong improvement, but the race is probabilistic, so a longer run (several hours, or overnight) or repeated trials would be needed to be sure.

**Remaining root-fix candidates** (if it comes back under (D)):
- **(C)** Drop led_task `kPeriodTicks` from `pdMS_TO_TICKS(33)` (30 Hz) to `pdMS_TO_TICKS(100)` (10 Hz). Enough for breathing and rainbow.
- **(B)** Stop touching `m5::In_I2C` directly. Funnel it through a dedicated I2C worker task and a queue. That is a large refactor.
- **(A)** File a bug on M5GFX's `i2c_context_t` and propose a fix that matches FreeRTOS-Kernel native priority-inheritance mutexes. That means changing upstream, which is a lot of work.

---

## 2. AXP2101 internal state corrupts when the M5 base is attached (LCD backlight goes out)

**Symptom**: on a CoreS3 with the M5 base, with LED control code enabled, the LCD backlight goes out some time after boot. Recovery needs a full power cut (unplug USB and the battery together). A soft reset does not bring it back.

**History**:
- 2026-05: first seen. The code did not write the AXP2101 directly, but it did include an I2C scan. Removing the scan made it stop, once.
- 2026-06: came back, intermittently, when PY32 LED control was restored.

**How to reproduce**: not fully pinned down. It seems to happen over tens of minutes to a few hours once LED control code is running (access to the PY32 at `0x6F` through `Py32Expander`).

**Dump evidence** (M5 base, compared with the spec in `docs/py32_ioexpander.md`):
- AXP2101 register `0x03` (OTP/FW version, a fixed burned-in value) should be `0x4A` but returns **`0x0C`** (sanity beacon MISMATCH).
- AXP2101 registers `0x20` through `0xA3` are **all 0** (a healthy Takao base shows values).
- AXP2101 register `0x90` (LDO enable) is `0x00`, so DLDO1 (the CoreS3 LCD backlight) is disabled. The panel is still drawing, but the backlight is off.
- AW9523 and the PY32 still answer normally (reads are stable, ID and known constants match).
- Only the AXP2101 is in the state "I2C ACKs, but the internal registers are wiped".

**Likely cause** (not confirmed):
- Hypothesis A: electrical noise while driving the PY32 LEDs (WS2812 high-frequency signalling, inrush when servo power switches) couples into the I2C bus or the AXP2101 and the AXP2101 state machine falls over.
- Hypothesis B: some code path writes the AXP2101 by accident (a grep of the current tree does not find one).
- Hypothesis C: the AXP2101 itself enters a thermal or undervoltage fault, turns every rail off, and then refuses re-init.

**What is being used to look** (`main/i2c_dump.cpp`):
- Dump AXP2101, AW9523, and PY32 registers in one pass right after boot.
- Sanity beacon against hardware constants such as `0x03`.
- A `*` marker when two reads in a row disagree.
- A probe of whether the AXP2101 still accepts writes (force `reg 0x90 = 0xBF`, then read it back).

**Current workaround**:
- Physical: when it happens, unplug USB and the battery together.
- Software: `kLedTaskDisabledForDebug = true` (shared with item 1) to stop the repeated I2C traffic.

**Possible root fixes**:
- Depends on the AXP2101 write probe:
  - If writes still take effect, add a recovery path that re-runs M5Unified's AXP2101 init at boot.
  - If writes do not take effect, the cause is electrical, and the fix is on the hardware side (bypass capacitors, stronger I2C pull-ups, a separate LED supply).

---

## 3. The cores3 app partition has about 2% free

**Symptom**: the cores3 `stackchan_idf.bin` is 4,093,376 bytes. The app partition is `0x400000` (4 MiB). About 2% is left. The linker warns that the partition is nearly full.

**How to reproduce**:
1. Build with `BOARD=cores3` (host `make build` or Docker `make build-docker`).
2. Check the size of `build-cores3/stackchan_idf.bin`.

**Likely cause**: CoreS3 and StopWatch use `partitions_16mb.csv`, 4 MiB per OTA slot. The current firmware (expression engine, conversation, audio codecs, and so on) is close to that slot limit.

**Workaround**: not handled in this release. If a new feature fails to link, something has to be cut or the partitions have to be redrawn.

**Possible root fixes**:
- Enlarge the app partition (shrink storage or another region).
- Drop unused components or log strings.

---

## 4. atoms3r / atoms3 storage partition overflow (cause removed, not re-verified)

**History**: an earlier build flashed face-animation assets (about 5 MB) as a SPIFFS image in the storage partition. On `atoms3r` and `atoms3`, where storage is 1 MiB, `spiffsgen.py` stopped with `SpiffsFullError` and those two board firmwares could not be produced.

**Now**: v0.2.0 removed those assets and the drawing component, so the cause is gone. Builds and on-device checks for both boards have not been done yet. CI `release.yml` still leaves both boards as `allow_failure` and attaches an artifact only when the build passes.
