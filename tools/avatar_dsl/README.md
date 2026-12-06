<!--
SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
SPDX-License-Identifier: BSL-1.0
-->

# Avatar DSL

A compiler from a small Lua-like imperative language to `AVDS` bytecode. The Stack-chan firmware's `components/avatar_vm` runs that bytecode to draw the avatar face. The same source is a Node 18+ CLI and a browser build you can import from `<script type="module">` (ESM).

## Why a DSL

The old face was **drawing code hard-coded in C++** under `components/avatar/{face,eye,eyebrow,mouth,effect}.cpp`, so every change to an expression, a part's coordinates, a colour, or a branch needed a firmware rebuild. Bytecode changes that:

1. Posting an `.avbc` to `POST /api/avatar-dsl` (the on-device Wi-Fi settings endpoint) swaps the face immediately.
2. The default face is `assets/default_face.avdsl`, compiled in CI and embedded in the firmware (the source stays diffable in Git).
3. The browser live preview (`avatar_module` in `tools/settings.html`) runs the same bytecode, so edit, check in the browser, and send stay pixel-equivalent.

## Grammar — Lua-like imperative

```lua
-- Comments run from `-- ` to the end of the line.
-- Literals: 1.5, 100, 0xFFFF, true, false
-- Identifiers: snake_case
-- Operators, low precedence to high:
--   or
--   and
--   == != ~=                -- `~=` is boolean XOR (the Lua token, with a different meaning)
--   < <= > >=
--   + -
--   * / %
--   unary -  /  not
-- Built-in constants (the compiler substitutes the value):
--   NEUTRAL=0 HAPPY=1 SAD=2 ANGRY=3 DOUBT=4 SLEEPY=5  -- expression enum
--   true=1 false=0

-- User function
fn helper(p1, p2)
  let local_var = p1 + p2 * 2          -- local (can be assigned again)
  if local_var > 100 then
    return                              -- early return (no value)
  end
end

-- Control
if cond then ... elif cond then ... else ... end
while cond do ... end                   -- nothing stops an infinite loop; that is the author's job

-- Drawing builtins (no return value):
--   fill_rect(x, y, w, h, color)
--   fill_circle(cx, cy, r, color)
--   fill_triangle(x0, y0, x1, y1, x2, y2, color)
--   begin_group(x, y, w, h) / end_group()
-- Math builtins (return a value):
--   min(a, b), max(a, b), clamp(v, lo, hi)
--   abs(x), floor(x), round(x), sqrt(x)
--   sz(s)  -- max(1, s * canvas_scale)  (drawn size is at least 1 px)
--   tx(bx) -- canvas_w/2 + (bx - 160) * canvas_scale   (320×240 design X to screen X)
--   ty(by) -- canvas_h/2 + (by - 120) * canvas_scale   (same for Y)

-- Read-only context variables (injected by the host):
--   canvas_w canvas_h canvas_scale now_ms
--   breath eye_open gaze_h gaze_v mouth_open    -- 0..1 / -1..1
--   expr expr_from expr_blend                     -- enum 0..5 / 0..1 ease
--   expr_hold_to expr_hold_blend                  -- interrupted pair (one level of nesting)
--   primary background secondary balloon_fg balloon_bg   -- RGB565
--   eye_radius eye_off_x eye_off_y
--   brow_off_x brow_off_y
--   mouth_off_x mouth_off_y
--   mouth_min_w mouth_max_w mouth_min_h mouth_max_h
--   eyebrows_visible

-- Entry point (required, no arguments)
fn draw()
  fill_circle(tx(160), ty(120), sz(eye_radius), primary)
end
```

A fuller example is [assets/default_face.avdsl](../../assets/default_face.avdsl).

### Presets shipped in the tree

Every `.avdsl` file under `assets/` is a preset. The header buttons in the WASM preview (`wasm/avatar.html`) switch them immediately. On the device, `POST /api/avatar-dsl` with the `.avbc` swaps the face.

| Preset | File | What it is |
|---|---|---|
| `default` | [default_face.avdsl](../../assets/default_face.avdsl) | Equivalent to the old C++ `face.cpp`. Full set: 6 expressions, eyebrows, and expression effects (heart, anger, sweat, and the rest) |
| `omega` | [omega_mouth.avdsl](../../assets/omega_mouth.avdsl) | `default` with the mouth replaced by an omega shape (a ring mask plus a centre peak). The sample for "swap one part" |
| `aokko` | [aokko_face.avdsl](../../assets/aokko_face.avdsl) | aokko-face style: tall pill eyes, three lashes (an arc fan when open, three vertical bars when closed), a hexagram cheek, and a wide mouth. No eyebrows and no expression effects |
| `grok` | [grok_face.avdsl](../../assets/grok_face.avdsl) | The Grok bot face. A round body and asymmetric capsule eyes. Expression parameters are interpolated with `expr_from`, `expr_hold_*`, and `expr_blend` |

## Bytecode file format (`.avbc`)

```
Header (16 bytes, all little-endian):
  0x00  magic "AVDS"        (4 bytes)
  0x04  version             (u16 = 1)
  0x06  flags               (u16, reserved 0)
  0x08  const_count         (u16)
  0x0A  fn_count            (u16)
  0x0C  code_size           (u16, bytes)
  0x0E  entry_fn_id         (u16, 0 = `fn draw()`)
Const table: const_count × (1 byte tag + payload)
  tag 0x01: f32 (4 bytes)
  tag 0x02: i32 (4 bytes)
  tag 0x03: RGB565 color (2 bytes)
Fn table:   fn_count × 6 bytes
  u16 code_offset, u8 param_count, u8 local_count, u16 reserved
Code: code_size bytes (JMP / Jz / Jnz offsets are relative to this section)
```

The source of truth for opcodes and variable IDs is [components/avatar_vm/include/avatar_vm/opcodes.hpp](../../components/avatar_vm/include/avatar_vm/opcodes.hpp) ([tools/avatar_dsl/opcodes.js](opcodes.js) is the JavaScript mirror). It is a stack VM. Every value is a single `float32`.

## Usage

### Node CLI (build time, or by hand)

```sh
node tools/avatar_dsl/cli.mjs assets/default_face.avdsl /tmp/out.avbc
```

A firmware build (`make build`) calls this from CMake (`components/avatar_vm/CMakeLists.txt`) and embeds the bytecode with `EMBED_FILES`. The WASM preview build (`wasm/build.sh`) runs the same CLI to generate `default_face_avbc.h` (a byte array) and passes it to emcc.

### Browser

```html
<script type="module">
  import { compile } from './tools/avatar_dsl/compile.js';
  const src = document.getElementById('dsl').value;
  let buf;
  try { buf = compile(src); }   // ArrayBuffer
  catch (e) { showError(e.message); return; }
  await fetch('http://stackchan-XXXXXX.local/api/avatar-dsl',
              { method: 'POST', body: buf });
</script>
```

Success is HTTP 200 and `{"ok":true,"saved":N,"live":true}` (`live=false` means NVS was written but the render task failed to hot-swap, which should not happen).

For the live preview, `ccall` `avatar_load_bytecode(ptr, len)` in `wasm/avatar_wasm.cpp`. Copy the byte array onto the WASM heap first, then pass the pointer. The face swaps in place.

### Back to the default

```sh
curl -X POST http://stackchan-XXXXXX.local/api/avatar-dsl/reset
```

Deletes the blob from NVS and reloads the default embedded at build time. No hard reboot.

## Limits

- Stack depth 64, at most 256 locals per function, at most 256 functions, code section 64 KiB
- The only numeric type is `f32`. Colours travel as `f32` and are cast to `u16` when a drawing call runs
- No string literals and no text drawing (the balloon stays in C++)
- `fill_round_rect` / `draw_round_rect` are reserved opcodes (0x43 / 0x44) and are not implemented
- The only loop is `while`. There is no `for`, no arrays, no tables, and no closures
- Dividing by zero in floating point stops that run with `VmError::DivideByZero` (that frame's drawing stops; the next frame tries again)

## Troubleshooting

| What you see | Likely cause |
|---|---|
| `bad magic` | The file you sent is not an `.avbc`, or it is from another version |
| `bad version` | The compiler is old, or this firmware does not know the format |
| The expression does not change after a hot swap | The hot swap itself applied (and NVS was written). The draw loop's condition never branches. Check that it reads `expr` |
| A part is in the right place on CoreS3 and clipped on AtomS3R | The design coordinates were not passed through `tx` / `ty` / `sz` |
| An old circle stays on screen each time `fill_circle` changes the expression | The `begin_group` bounding box does not cover the full range of motion (what the direct-canvas strategy assumes) |

The longer spec is [docs/avatar_dsl.md](../../docs/avatar_dsl.md).
