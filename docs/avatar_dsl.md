<!--
SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
SPDX-License-Identifier: BSL-1.0
-->

# Stack-chan Avatar DSL — spec, samples, and bytecode

> Public spec for the **avatar drawing DSL** shipped with `stackchan-idf` from v0.4.0 on.

The firmware draws the avatar face by compiling a small **drawing DSL** (a Lua-like imperative language) to bytecode and running it on a built-in VM. It replaces the old hard-coded C++ face so the face can be swapped without a rebuild.

- **Source language**: a small Lua subset (functions, locals, `if` / `while`)
- **Bytecode**: a stack VM, one-byte opcodes, a single float32 type
- **Compiler**: the JavaScript implementation in `tools/avatar_dsl/`. It runs as a Node CLI and inline in the browser
- **Engine**: `components/avatar_vm/` in the firmware (C++20 / `tl::expected`). The WASM preview (`avatar_module.js`) runs the same VM
- **Delivery**: `POST /api/avatar-dsl` over Wi-Fi saves it to NVS and applies it immediately
- **Default face**: [assets/grok_face.avdsl](https://github.com/JosssphZhou/groki-bot/blob/main/assets/grok_face.avdsl) (compiled at build time and embedded in the firmware. `default_face.avdsl` remains as a preset)

---

## 1. Quick start

### Browser preview (`avatar.html`)

Open the [web preview](https://josssphzhou.github.io/groki-bot/avatar.html). The right side of the page is the "face drawing DSL — edit and apply immediately" editor.

1. Edit the text area.
2. **Compile and apply** (or `Ctrl/Cmd + Enter`) updates the preview immediately.
3. When you like it, **Download .avbc** saves the bytecode.
4. To the device:
   ```sh
   curl --data-binary @face.avbc \
        -X POST http://stackchan-XXXXXX.local/api/avatar-dsl
   # → {"ok":true,"saved":<N>,"live":true}
   ```
5. Back to the default:
   ```sh
   curl -X POST http://stackchan-XXXXXX.local/api/avatar-dsl/reset
   ```

The face is stored in the device NVS, so it survives a reboot.

### Smallest hello

```lua
fn draw()
  fill_circle(tx(160), ty(120), sz(40), primary)
end
```

A file that draws one white circle in the centre (about 30 bytes of bytecode).

---

## 2. Grammar

### 2.1 Syntax

```
program     := fn_decl+
fn_decl     := 'fn' IDENT '(' params? ')' block 'end'
params      := IDENT (',' IDENT)*
block       := stmt*
stmt        := let_stmt | assign_stmt | if_stmt | while_stmt
             | return_stmt | expr_stmt
let_stmt    := 'let' IDENT '=' expr            -- create a local, or write an existing one
assign_stmt := IDENT '=' expr                  -- assign an existing local again
if_stmt     := 'if' expr 'then' block
               ('elif' expr 'then' block)*
               ('else' block)?
               'end'
while_stmt  := 'while' expr 'do' block 'end'
return_stmt := 'return'                        -- no return value
expr_stmt   := expr                            -- usually a function call
expr        := ...                             -- see operator precedence in section 2.3
```

### 2.2 Lexical rules

- **Comment**: `--` to the end of the line
- **Identifier**: `[a-zA-Z_][a-zA-Z0-9_]*`. `snake_case` is the usual style
- **Keywords (reserved)**:
  `fn end let if then elif else while do return and or not true false`
- **Number literals**:
  - Decimal integers: `42`, `-1`
  - Hex integers: `0xFFFF` (either case)
  - Floats: `1.5`, `.5`, `1e3`, `1.5e-2`
  - Booleans: `true` / `false` (stored as `1.0` / `0.0`)
- **Operator tokens**: `+ - * / % == != ~= < <= > >= = ( ) ,`
  - `~=` is **boolean XOR**. It is not Lua's "not equal". In this DSL `!=` is not-equal and `~=` is exclusive or on booleans
- **String literals**: **not supported** (text drawing is reserved for later)

### 2.3 Operator precedence

Low to high:

| Precedence | Operators | Associativity | Meaning |
|---|---|---|---|
| 1 | `or` | left | Logical or (short-circuit) |
| 2 | `and` | left | Logical and (short-circuit) |
| 3 | `== != ~=` | left | Equality / boolean XOR |
| 4 | `< <= > >=` | left | Comparison |
| 5 | `+ -` | left | Add and subtract |
| 6 | `* / %` | left | Multiply, divide, remainder |
| 7 | unary `-`, `not` | right | Negate / logical not |
| 8 | call / identifier / number / `()` | — | Primary |

Logical operators short-circuit: `cond and expr` does not evaluate `expr` when `cond` is false. Comparison and logic results are the floats `0.0` or `1.0`.

### 2.4 Functions

- Every function is declared as **`fn name(params) ... end`**.
- **`fn draw()`** is required. It takes no arguments and is the entry point (bytecode `entry_fn_id = 0`).
- User functions do not return a value (`return` is only an early return; you cannot push a value).
- Arguments are evaluated left to right and stored in local slots 0..N-1.
- At most **256 local slots** per function, arguments included.
- At most **256 functions** in total.

### 2.5 Locals

- `let name = expr` creates a local, or assigns an existing name.
- Function scope. There is no block scope (a `let` inside `if` lives until the end of the function).
- Assign again with `name = expr` (no `let`). Assigning a name that was never declared is a compile error.
- A `let` may hide a context variable of the same name (shadowing is allowed).

### 2.6 Calls

```
call := IDENT '(' (expr (',' expr)*)? ')'
```

- Builtins (`fill_rect`, `tx`, and the rest) and user functions use the same syntax.
- Drawing builtins are used as expression statements (`fill_rect(...)`). Math builtins are used inside expressions.
- Argument counts are checked at compile time.

---

## 3. Builtins

### 3.1 Math (returns a value)

| Name | Arguments | Meaning |
|---|---|---|
| `min(a, b)` | 2 | Smaller number |
| `max(a, b)` | 2 | Larger number |
| `clamp(v, lo, hi)` | 3 | Clamp `v` to `[lo, hi]` |
| `abs(x)` | 1 | Absolute value |
| `floor(x)` | 1 | Floor |
| `round(x)` | 1 | Round (`std::round`, not half-to-even) |
| `sqrt(x)` | 1 | Square root |
| `sz(s)` | 1 | `max(1, s * canvas_scale)` — drawn size is at least 1 px |
| `tx(bx)` | 1 | Design coordinate (320×240, centre 160, 120) to screen X |
| `ty(by)` | 1 | Same, to screen Y |

With `tx` / `ty` / `sz`, coordinates written for 320×240 scale automatically on CoreS3 (320×240) and on AtomS3R (128×128, scale 0.4), and stay centred.

### 3.2 Drawing (no return value)

| Name | Arguments | Meaning |
|---|---|---|
| `fill_rect(x, y, w, h, color)` | 5 | Filled rectangle |
| `fill_circle(cx, cy, r, color)` | 4 | Filled circle |
| `fill_triangle(x0,y0,x1,y1,x2,y2,color)` | 7 | Filled triangle |
| `begin_group(x, y, w, h)` | 4 | Start a group (see section 3.3) |
| `end_group()` | 0 | End a group |

Coordinates are cast to `int16_t` before the drawing API. Colours are cast to `uint16_t` (RGB565).

### 3.3 Groups (important)

`begin_group(x, y, w, h)` / `end_group()` wrap a part made of several primitives (an eye, a mouth, an effect) in a bounding box that covers how far that part can move.

- On the **buffer strategy** (CoreS3 and other boards with PSRAM), `begin_group` / `end_group` are a **no-op**. The whole screen is cleared and redrawn every frame anyway.
- On the **direct strategy** (AtomS3R and other boards without PSRAM), only the box is cleared to the background, the primitives inside are drawn into an SRAM sprite, and the sprite is blitted to the panel at the end. **A box that is too small leaves ghosts from the previous frame**, so the box has to cover the full range of motion.

Example (an eye, boxed by the radius plus 16 px on each side):
```lua
begin_group(cx - r - 16, cy - r - 16, (r + 16) * 2, (r + 16) * 2)
  fill_circle(cx + gaze_h * 3, cy + gaze_v * 3, r, primary)
end_group()
```

---

## 4. Context variables (read-only)

All of them are read as floats. The animator updates the dynamic ones just before `tick()`.

| Name | Type | Range | Meaning |
|---|---|---|---|
| `canvas_w`, `canvas_h` | int | 64..1280 | Screen size in pixels |
| `canvas_scale` | float | (0, ∞) | `min(canvas_w/320, canvas_h/240)` |
| `now_ms` | u32 → float | — | Frame time in milliseconds |
| `breath` | float | 0..1 | Breathing phase |
| `eye_open` | float | 0..1 | Blink (0 = closed) |
| `gaze_h`, `gaze_v` | float | -1..+1 | Gaze saccade |
| `mouth_open` | float | 0..1 | How far the mouth is open |
| `expr` | enum | 0..5 | Expression (the constants below). During a transition this is the **destination** |
| `expr_from` | enum | 0..5 | **Start** of an expression transition. While idle, the same as `expr` |
| `expr_blend` | float | 0..1 | Ease of the expression transition. 0 = fully the from pose, 1 = fully `expr` |
| `expr_hold_to` | enum | 0..5 | Destination of an interrupted transition. While idle, the same as `expr_from` |
| `expr_hold_blend` | float | 0..1 | Mix of the interrupted pose. The from pose is lerp(`expr_from`, `expr_hold_to`, `expr_hold_blend`) |
| `primary` | u16 → float | RGB565 | Foreground (default white `0xFFFF`) |
| `background` | u16 → float | RGB565 | Background (default black `0x0000`) |
| `secondary` | u16 → float | RGB565 | Reserved colour (default yellow `0xFFE0`) |
| `balloon_fg`, `balloon_bg` | u16 → float | RGB565 | Balloon colours |
| `eye_radius` | float | 1..20 | Eye radius (FaceTuning) |
| `eye_off_x`, `eye_off_y` | float | -40..40 | Eye offset (applied symmetrically) |
| `brow_off_x`, `brow_off_y` | float | -40..40 | Eyebrow offset |
| `mouth_off_x`, `mouth_off_y` | float | -60..60 | Mouth offset |
| `mouth_min_w`, `mouth_max_w` | int → float | 4..200 | Mouth width range |
| `mouth_min_h`, `mouth_max_h` | int → float | 1..120 | Mouth height range |
| `eyebrows_visible` | bool | 0/1 | Whether eyebrows are drawn |

### Expression enum (constants expanded at compile time)

| Identifier | Value |
|---|---|
| `NEUTRAL` | 0 |
| `HAPPY` | 1 |
| `SAD` | 2 |
| `ANGRY` | 3 |
| `DOUBT` | 4 |
| `SLEEPY` | 5 |

---

## 5. Samples

### 5.1 A simple face that changes colour with the expression

```lua
fn draw()
  let face_color = primary
  if expr == ANGRY then face_color = 0xF800   -- red
  elif expr == HAPPY then face_color = 0xFFE0  -- yellow
  elif expr == SLEEPY then face_color = 0x4208 -- dark grey
  end

  begin_group(0, 0, canvas_w, canvas_h)
  -- two eyes
  fill_circle(tx(110), ty(110), sz(12), face_color)
  fill_circle(tx(210), ty(110), sz(12), face_color)
  -- mouth (opens with mouth_open)
  let mh = sz(4 + mouth_open * 30)
  let mw = sz(60)
  fill_rect(tx(160) - mw / 2, ty(170) - mh / 2, mw, mh, face_color)
  end_group()
end
```

### 5.2 Pupils that follow the gaze

`gaze_h` / `gaze_v` (-1..+1) move the pupils with the saccade or a manual gaze.

```lua
fn eye(cx, cy, r)
  let px = cx + gaze_h * (r * 0.4)
  let py = cy + gaze_v * (r * 0.4)
  begin_group(cx - r - 4, cy - r - 4, (r + 4) * 2, (r + 4) * 2)
  fill_circle(cx, cy, r, background)              -- sclera
  fill_circle(cx, cy, r - 1, primary)              -- disc
  fill_circle(px, py, round(r * 0.45), background) -- pupil
  end_group()
end

fn draw()
  eye(tx(110), ty(110), sz(16))
  eye(tx(210), ty(110), sz(16))
end
```

### 5.3 An effect that pulses with the breath

```lua
fn draw()
  let pulse = sz(6 + breath * 4)
  fill_circle(tx(40), ty(40), pulse, primary)
end
```

### 5.4 A full replacement (the default face)

A one-to-one port of `face` / `eye` / `eyebrow` / `mouth` / `effect.cpp` is in
[`assets/default_face.avdsl`](https://github.com/JosssphZhou/groki-bot/blob/main/assets/default_face.avdsl)
(about 200 lines). Use it as the reference when writing a new face.

---

## 6. Bytecode spec (`.avbc` file format)

Everything is **little-endian**. The JS compiler generates it
([`tools/avatar_dsl/compile.js`](https://github.com/JosssphZhou/groki-bot/blob/main/tools/avatar_dsl/compile.js)).
The C++ VM decodes and runs it
([`components/avatar_vm/`](https://github.com/JosssphZhou/groki-bot/tree/main/components/avatar_vm)).

### 6.1 Header (fixed 16 bytes)

| Offset | Size | Field | Value / meaning |
|---|---|---|---|
| 0x00 | 4 | magic | ASCII `"AVDS"` (`0x53445641` little-endian) |
| 0x04 | 2 | version | `1` (bump on a breaking change) |
| 0x06 | 2 | flags | Reserved, currently `0` |
| 0x08 | 2 | const_count | Entries in the constant table (at most 256) |
| 0x0A | 2 | fn_count | Entries in the function table (at most 256) |
| 0x0C | 2 | code_size | Bytes in the code section (≤ 65535) |
| 0x0E | 2 | entry_fn_id | Entry function id, usually `0` (`draw`) |

### 6.2 Constant table

`const_count` entries. Each entry is variable length:

| Tag | Bytes after the tag | Contents |
|---|---|---|
| `0x01` F32 | 4 | f32 little-endian |
| `0x02` I32 | 4 | i32 little-endian (the VM converts it to f32) |
| `0x03` Color | 2 | u16 little-endian (RGB565; the VM converts it to f32) |
| `0x04` String | (reserved) | For future text drawing. Not implemented |

### 6.3 Function table

`fn_count` entries, 6 bytes each:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | `code_offset` (offset inside the code section, little-endian) |
| 2 | 1 | `param_count` (≤ `local_count`) |
| 3 | 1 | `local_count` (arguments plus `let` locals) |
| 4 | 2 | Reserved, `0` |

### 6.4 Code section

`code_size` bytes. One-byte opcode plus a variable operand.
`Jmp` / `Jz` / `Jnz` offsets are a signed offset from the PC just after the operand (the same rule as a typical ISA).

### 6.5 Opcode list

Every stack value is `float32`.

#### Stack

| Op | Mnemonic | Operand | Meaning |
|---|---|---|---|
| `0x01` | PUSH_F32 | 4B f32 | Push an immediate |
| `0x02` | PUSH_I8 | 1B i8 | Push i8 converted to f32 |
| `0x03` | PUSH_I16 | 2B i16 | Push i16 converted to f32 |
| `0x04` | PUSH_CONST | 1B id | Push constant table `[id]` |
| `0x05` | PUSH_VAR | 1B id | Push a context variable |
| `0x06` | PUSH_LOCAL | 1B slot | Push local `[slot]` |
| `0x07` | STORE_LOCAL | 1B slot | Pop the top into local `[slot]` |
| `0x08` | POP | — | Drop the top |
| `0x09` | DUP | — | Duplicate the top |

#### Arithmetic (binary ops are `pop b; pop a; push f(a,b)`; unary ops are `pop a; push f(a)`)

| Op | Mnemonic | Arity | Meaning |
|---|---|---|---|
| `0x10` | ADD | 2 | `a + b` |
| `0x11` | SUB | 2 | `a - b` |
| `0x12` | MUL | 2 | `a * b` |
| `0x13` | DIV | 2 | `a / b` (`DivideByZero` on division by zero) |
| `0x14` | NEG | 1 | `-a` |
| `0x15` | MIN | 2 | `min(a, b)` |
| `0x16` | MAX | 2 | `max(a, b)` |
| `0x17` | ABS | 1 | `|a|` |
| `0x18` | FLOOR | 1 | `floor(a)` |
| `0x19` | ROUND | 1 | `round(a)` |
| `0x1A` | MOD | 2 | `fmod(a, b)` |
| `0x1B` | SQRT | 1 | `sqrt(a)` |
| `0x1C` | CLAMP | 3 | `pop hi, lo, v; push clamp(v,lo,hi)` |
| `0x1D` | SCALE | 1 | `max(1, a * canvas_scale)` |
| `0x1E` | TX | 1 | `canvas_w/2 + (a - 160) * canvas_scale` |
| `0x1F` | TY | 1 | `canvas_h/2 + (a - 120) * canvas_scale` |

#### Compare and logic (results are `0.0` / `1.0`)

| Op | Mnemonic | Arity | Meaning |
|---|---|---|---|
| `0x20` | EQ | 2 | `a == b` |
| `0x21` | NE | 2 | `a != b` |
| `0x22` | LT | 2 | `a < b` |
| `0x23` | LE | 2 | `a <= b` |
| `0x24` | GT | 2 | `a > b` |
| `0x25` | GE | 2 | `a >= b` |
| `0x26` | NOT | 1 | Invert truth |
| `0x27` | AND | 2 | 1 if both are non-zero |
| `0x28` | OR | 2 | 1 if either is non-zero |
| `0x29` | XOR | 2 | 1 if exactly one is non-zero |

#### Control flow

| Op | Mnemonic | Operand | Meaning |
|---|---|---|---|
| `0x30` | JMP | 2B i16 | Unconditional branch (offset = PC after the operand + i16) |
| `0x31` | JZ | 2B i16 | Branch if top is 0 (the top is popped) |
| `0x32` | JNZ | 2B i16 | Branch if top is non-zero (the top is popped) |
| `0x33` | CALL | 1B fn_id | Call, assuming the arguments are already on the stack |
| `0x34` | RET | — | Return from the function (RET in the root frame ends the run) |

#### Drawing (arguments are in declaration order, sitting on the stack bottom to top when the op runs)

| Op | Mnemonic | Pops | Arguments (push order) |
|---|---|---|---|
| `0x40` | FILL_RECT | 5 | `x, y, w, h, color` |
| `0x41` | FILL_CIRCLE | 4 | `cx, cy, r, color` |
| `0x42` | FILL_TRIANGLE | 7 | `x0, y0, x1, y1, x2, y2, color` |
| `0x43` / `0x44` | (reserved) | — | Future `fill_round_rect` / `draw_round_rect` |
| `0x45` | BEGIN_GROUP | 4 | `x, y, w, h` |
| `0x46` | END_GROUP | 0 | — |

#### Context variable IDs

For `PUSH_VAR <id>` (one byte):

| ID | Name | ID | Name | ID | Name |
|---|---|---|---|---|---|
| 0x00 | `canvas_w` | 0x0A | `primary` | 0x14 | `mouth_off_x` |
| 0x01 | `canvas_h` | 0x0B | `background` | 0x15 | `mouth_off_y` |
| 0x02 | `canvas_scale` | 0x0C | `secondary` | 0x16 | `mouth_min_w` |
| 0x03 | `now_ms` | 0x0D | `balloon_fg` | 0x17 | `mouth_max_w` |
| 0x04 | `breath` | 0x0E | `balloon_bg` | 0x18 | `mouth_min_h` |
| 0x05 | `eye_open` | 0x0F | `eye_radius` | 0x19 | `mouth_max_h` |
| 0x06 | `gaze_h` | 0x10 | `eye_off_x` | 0x1A | `eyebrows_visible` |
| 0x07 | `gaze_v` | 0x11 | `eye_off_y` | 0x1B | `cheeks_visible` |
| 0x08 | `mouth_open` | 0x12 | `brow_off_x` | 0x1C | `cheek_radius` |
| 0x09 | `expr` | 0x13 | `brow_off_y` | 0x1D | `cheek_off_x` |
| 0x1E | `cheek_off_y` | 0x1F | `expr_from` | 0x20 | `expr_blend` |
| 0x21 | `expr_hold_to` | 0x22 | `expr_hold_blend` | | |

> Source of truth: [components/avatar_vm/include/avatar_vm/opcodes.hpp](https://github.com/JosssphZhou/groki-bot/blob/main/components/avatar_vm/include/avatar_vm/opcodes.hpp)
> (C++) and [tools/avatar_dsl/opcodes.js](https://github.com/JosssphZhou/groki-bot/blob/main/tools/avatar_dsl/opcodes.js) (the JavaScript mirror).

### 6.6 Execution model and resource limits

- Operand stack depth: **64**
- Locals per function: **256** (arguments included)
- Call stack (call depth): **16**
- Functions: **256**
- Constant-table entries: **256**
- Code section size: **65535** bytes
- Division by zero (`DIV` / `MOD`) aborts that frame's drawing with `VmError::DivideByZero`
- A bad offset or a bad id does the same with `VmError::JumpOutOfBounds` and similar errors
- The whole bytecode file, as stored in NVS, is capped at **32 KiB**

Anything over those limits is rejected **at compile time** (JS) or **at decode time** (C++). If the file is within the limits after compilation, the VM does not fall over while running (the exception is division by zero).

### 6.7 Checks at decode time

`decode()` checks:

- Magic `"AVDS"`, version 1
- Each section fits in its declared size (Truncated)
- Constant tags are known (BadConstTag)
- `entry_fn_id` is inside `fn_count`, `code_offset < code_size`, and `param_count == 0`
- Every function has `local_count >= param_count`

Checked again at run time: unknown opcode (UnknownOpcode), unknown var / const / fn id, stack underflow or overflow, call-stack overflow, a jump out of range, and division by zero.

---

## 7. Workflow: edit, then deliver

| Step | Tool | Output |
|---|---|---|
| 1. Write the DSL | A text editor | `face.avdsl` |
| 2. Preview in the browser | [`avatar.html`](https://josssphzhou.github.io/groki-bot/avatar.html) | Immediate |
| 3. Compile to bytecode | The browser "Download .avbc" button, or `node tools/avatar_dsl/cli.mjs face.avdsl face.avbc` | `face.avbc` |
| 4. Write it to the device | `curl -X POST --data-binary @face.avbc http://stackchan-XXXXXX.local/api/avatar-dsl` | Applied immediately and saved to NVS |
| 5. Revert | `curl -X POST http://stackchan-XXXXXX.local/api/avatar-dsl/reset` | Back to the embedded default |

To **build a face into the firmware**, edit
[`assets/default_face.avdsl`](https://github.com/JosssphZhou/groki-bot/blob/main/assets/default_face.avdsl)
and run `make build BOARD=<board>`. CMake runs `node cli.mjs`, produces `default_face.avbc`, and embeds it with `EMBED_FILES`.

---

## 8. Known limits / candidates for phase 2

- **No strings and no text drawing.** The speech balloon is still drawn in C++
- **`fill_round_rect` / `draw_round_rect` are not implemented** (the opcodes are only reserved)
- **The only loop is `while`.** There is no `for`, no arrays, no tables, and no closures
- **No alpha blend and no gradient** (only M5GFX solid RGB565 fills)
- **No upload over BLE** (HTTP only. A BLE characteristic is a later task)
- Face tuning (`FaceTuning`) overlaps the DSL: both are readable as context variables today, so they can be set twice. The plan is to fold that into the DSL later

---

## 9. References

- Source: <https://github.com/JosssphZhou/groki-bot>
- DSL compiler (JS): [`tools/avatar_dsl/`](https://github.com/JosssphZhou/groki-bot/tree/main/tools/avatar_dsl)
- VM (C++): [`components/avatar_vm/`](https://github.com/JosssphZhou/groki-bot/tree/main/components/avatar_vm)
- Default face: [`assets/default_face.avdsl`](https://github.com/JosssphZhou/groki-bot/blob/main/assets/default_face.avdsl)
- Browser preview: <https://josssphzhou.github.io/groki-bot/avatar.html>
- Web flasher: <https://josssphzhou.github.io/groki-bot/>
- Settings page: <https://josssphzhou.github.io/groki-bot/settings.html>

License: BSL-1.0 (same as the repository)
