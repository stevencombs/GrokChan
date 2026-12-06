<!--
SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
SPDX-License-Identifier: BSL-1.0
-->

# PY32 IO Expander — spec notes

Spec for the IO expander (PY32IOExpander) on the M5Stack StackChan base board: a **PY32 microcontroller (Puya PY32F003)** used as an I2C slave. One chip covers GPIO expansion, ADC, PWM, and a dedicated RAM and driver for WS2812 NeoPixels.

The primary source for this document is the official M5Stack BSP at
[`~/repos/StackChan-BSP/src/drivers/PY32IOExpander/`](file:~/repos/StackChan-BSP/src/drivers/PY32IOExpander/PY32IOExpander.cpp)
(M5Stack Technology / MIT License). **This repository treats that tree as read-only reference** and does not copy the code as-is (see `CLAUDE.md`).

---

## 1. I2C parameters

| Item | Value |
|---|---|
| Default I2C address | **`0x6F`** |
| Bus | **Internal I2C** on CoreS3 / the Takao base (M5Unified `In_I2C`) |
| Clock | 100 kHz (BSP default; 400 kHz is expected to work) |
| Transaction shape | `S + ADDR_W + REG + DATA*N + P` (a typical 8-bit register pointer plus data) |

> **Important**: the **AXP2101 (`0x34`)** is on the same internal I2C bus.
> M5Unified's power driver owns it exclusively. **This driver must never touch `0x34`** (a bad write turns off the LCD backlight and similar rails).
> Do not scan I2C addresses that have not been identified.

---

## 2. Register map

| Address | Name | RW | Use |
|---|---|---|---|
| `0x00` | `REG_UID_L` | R | Device UID, low byte |
| `0x01` | `REG_UID_H` | R | Device UID, high byte |
| `0x02` | `REG_VERSION` | R | Firmware version (0 or 0xFF counts as no response, so `begin()` returns false) |
| `0x03` | `REG_GPIO_M_L` | RW | GPIO direction (pins 0-7): 0 = input, 1 = output |
| `0x04` | `REG_GPIO_M_H` | RW | Same, pins 8-15 |
| `0x05` | `REG_GPIO_O_L` | RW | GPIO output level (pins 0-7) |
| `0x06` | `REG_GPIO_O_H` | RW | Same, pins 8-15 |
| `0x07` | `REG_GPIO_I_L` | R | GPIO input level (pins 0-7) |
| `0x08` | `REG_GPIO_I_H` | R | Same, pins 8-15 |
| `0x09` | `REG_GPIO_PU_L` | RW | Pull-up enable (pins 0-7) |
| `0x0A` | `REG_GPIO_PU_H` | RW | Same, pins 8-15 |
| `0x0B` | `REG_GPIO_PD_L` | RW | Pull-down enable (pins 0-7) |
| `0x0C` | `REG_GPIO_PD_H` | RW | Same, pins 8-15 |
| `0x0D` | `REG_GPIO_IE_L` | RW | Interrupt enable (pins 0-7) |
| `0x0E` | `REG_GPIO_IE_H` | RW | Same, pins 8-15 — only the low 6 bits are valid (pins 8-13) |
| `0x0F` | `REG_GPIO_IT_L` | RW | Interrupt trigger (edge or level) |
| `0x10` | `REG_GPIO_IT_H` | RW | Same, high byte |
| `0x11` | `REG_GPIO_IS_L` | RW | Interrupt status (write 1 to clear) |
| `0x12` | `REG_GPIO_IS_H` | RW | Same, high byte |
| `0x13` | `REG_GPIO_DRV_L` | RW | Drive mode: 0 = push-pull, 1 = open-drain |
| `0x14` | `REG_GPIO_DRV_H` | RW | Same, high byte |
| `0x15` | `REG_ADC_CTRL` | RW | ADC control (see section 4) |
| `0x16` | `REG_ADC_D_L` | R | ADC value, low byte |
| `0x17` | `REG_ADC_D_H` | R | ADC value, high byte (12-bit) |
| `0x1B` | `REG_PWM1_DUTY_L` | RW | PWM channel 0 duty, low |
| `0x1C` | `REG_PWM1_DUTY_H` | RW | PWM channel 0 duty, high (bit7 = Enable, bit6 = Polarity, bits 3-0 = duty high) |
| `0x1D` | `REG_PWM2_DUTY_L` | RW | PWM channel 1, same layout |
| `0x1E` | `REG_PWM2_DUTY_H` | RW | |
| `0x1F` | `REG_PWM3_DUTY_L` | RW | PWM channel 2, same layout |
| `0x20` | `REG_PWM3_DUTY_H` | RW | |
| `0x21` | `REG_PWM4_DUTY_L` | RW | PWM channel 3, same layout |
| `0x22` | `REG_PWM4_DUTY_H` | RW | |
| **`0x24`** | **`REG_LED_CFG`** | **RW** | **bits [5:0] = active LED count (0..32), bit6 = refresh trigger, bit7 = unused (dangerous?)** |
| `0x25` | `REG_PWM_FREQ_L` | RW | Shared PWM frequency, low |
| `0x26` | `REG_PWM_FREQ_H` | RW | Shared PWM frequency, high |
| **`0x30`** | **`REG_LED_RAM_START`** | **W** | **Start of LED RAM. One LED = 2 bytes, RGB565 little-endian, up to 32 LEDs (64 bytes)** |

Registers 0x18-0x1A, 0x23, and 0x27-0x2F do not appear in the BSP (reserved or unpublished).

---

## 3. GPIO

- **16 pins** (pin 0..15). Interrupts exist only on pins 0-13.
- For one pin you write direction, then pull mode, drive mode, output level, and so on, each in its own register. A `_writeBit(reg_l, reg_h, pin, value)` helper switches the low and high byte for you.

**Init recipe** (output pin):
```cpp
expander.set_direction(pin, /*output*/true);
expander.digital_write(pin, false);   // start low
// setPullMode / setDriveMode if needed
```

### Pin assignment on the M5 Stack-chan base (checked on hardware)

| Pin | Use |
|---|---|
| `0` (`kPinServoPowerEnable`) | Servo power enable (high = on; servo traffic works 200 ms later) |
| `14` | WS2812 NeoPixel data line (12 on the body plus extras on a hat). The PY32 drives this internally. The host only touches the RAM and refresh in section 6 |

The other pins are unwired on the Stack-chan base, or their use is unknown.

---

## 4. ADC

- 4 channels (channel 1..4), 12-bit (0..4095)
- One-shot: write the start bit (bit6) and the channel (bits 2:0) to `REG_ADC_CTRL`, poll until the busy bit (bit7) clears, then read `REG_ADC_D_L/H`.
- One conversion is expected to finish in under 10 ms (the BSP polls 100 times in a plain busy loop).

```cpp
// channel: 1..4
writeRegister8(REG_ADC_CTRL, (1 << 6) | (channel & 0x07));
while (readRegister8(REG_ADC_CTRL) & (1 << 7)) { /* delay */ }
uint16_t value = readRegister8(REG_ADC_D_L) | (readRegister8(REG_ADC_D_H) << 8);
```

---

## 5. PWM

- 4 channels (channel 0..3), 12-bit duty (0..4095)
- One shared frequency for all four channels (`REG_PWM_FREQ_L/H`)
- In the duty high register (`_DUTY_H`), **bit7 = Enable**, **bit6 = Polarity**, and the low 4 bits are the high 4 bits of the duty
- The BSP `setPwmDuty` scales a 0-255 input to 0-4095 (`duty * 16`) and always sets bit7 (Enable)

---

## 6. LED strip (WS2812 NeoPixel) — the part this repository cares about

The PY32 owns the timing-critical WS2812 bit stream. The host only writes colour data into RAM and raises refresh. The ESP32 does not need GPIO bit-banging or RMT for this strip.

### 6.1 Capacity

- **32 LEDs maximum**
- 1 LED = **2 bytes, RGB565 little-endian** (64 bytes for a full strip)
- The M5 Stack-chan base is built with **12 LEDs** (on the back)

### 6.2 RGB565 bit layout

```
high byte (offset 1):  RRRRR GGG    (R 5 bits, G high 3 bits)
low byte  (offset 0):  GGG BBBBB    (G low 3 bits, B 5 bits)
```

So the two bytes for one LED are `[lo, hi]`, and an I2C write uses the same order:

```
write_register_block(REG_LED_RAM_START + index*2, [lo, hi])
```

RGB888 to RGB565 (BSP style):
```cpp
uint16_t color = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
```

### 6.3 Sequence

```
1. set_led_count(N)      → REG_LED_CFG[5:0] = N (0..32)
                            Keep bit6 (refresh) and bit7, and update only the low 6 bits.
2. write_led_colors(buf) → burst-write 2*N bytes from REG_LED_RAM_START
                            (N pairs of RGB565 little-endian)
3. refresh_leds()        → set bit6 of REG_LED_CFG (read-modify-write)
                            The PY32 shifts the buffer out on the NeoPixel line on the next frame.
                            The PY32 clears bit6 by itself.
```

`set_led_count(0)` turns the strip off.

### 6.4 A fatal bug in the old implementation (kept so it is not repeated)

The first `Py32Expander::write_led_colors` (early June 2026, before PY32 LED control was temporarily disabled) assumed "1 LED = **3 bytes** in GRB888 order (the WS2812 wire order)".
That does not match the real PY32 firmware protocol (**2 bytes, RGB565 little-endian**), so the writes did nothing and the LEDs did not change. An I2C scan done at the same time (a probe write to every address) also corrupted the AXP2101 (`0x34`) internal setup and turned the LCD backlight off.

**Lesson**: PY32 LED RAM is **RGB565 little-endian, not WS2812 wire order**. The official M5 BSP is the spec. Do not trust an empirical reverse-engineering pass once the LEDs are not reacting.

---

## 7. Identification and presence

`begin()` reads `REG_VERSION` and treats the probe as a success when the value is neither `0x00` nor `0xFF`. That answers "is a PY32 here?" without an I2C scan. This repository's `Py32Expander::probe()` uses the same pattern to tell an M5 base from a Takao base.

`readDeviceUID()` also returns a 16-bit UID. What it is for is unknown (per-unit identity, maybe).

---

## 8. Relationship to the driver inside M5Unified

Upstream M5Unified **does not include a PY32 driver** (it exists only in StackChan-BSP). This repository has a small implementation of its own in `components/board/io_expander_py32.{hpp,cpp}`, covering only servo power enable (pin 0) and the LED strip (section 6).

`IOExpander_Base` (from M5Unified) is a virtual interface for GPIO direction, output, pull, drive, and IRQ. This repository does not inherit it. The local type is a thin wrapper with only the calls that are needed.

---

## 9. Known unknowns / things still to check

- What `REG_LED_CFG` bit7 does. The BSP does not touch it. Writing it by accident has unknown effects (LEDs off, or an internal PY32 reset, are both possible). The safe update **reads the register, keeps bit7 and bit6 (the refresh trigger), and changes only the LED count**.
- Bit6 of `REG_LED_CFG` (refresh) looks one-shot: the PY32 is believed to clear it. A repeated refresh should read-modify-write every time.
- Registers `0x27-0x2F` (between LED CFG and the RAM start) have an unknown use.
- The real maximum of 100 kHz versus 400 kHz has not been measured.
- Output timing onto the WS2812 line (fixed parameters inside the PY32?).

---

## 10. References

- Upstream BSP: `~/repos/StackChan-BSP/src/drivers/PY32IOExpander/` (read-only / MIT)
- The excerpt implemented here: [components/board/io_expander_py32.cpp](../components/board/io_expander_py32.cpp) and [components/board/include/board/io_expander_py32.hpp](../components/board/include/board/io_expander_py32.hpp)
- M5Stack Stack-chan product page (schematic is not public):
  <https://shop.m5stack.com/products/stack-chan-cores3-takao-base-kit>
