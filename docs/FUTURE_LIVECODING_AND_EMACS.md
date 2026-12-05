# Future-Facing Speculation: SRR for Live-Coders, Algoravers, Emacs & LFE

> **Status:** RFC / Speculative Design Notes — **open for comment by live-coders, algoravers, Emacs, and LFE users** (not yet implemented).

This note explores how **SRR (Send / Receive / Reply + Pulse)** could serve as the low-level hardware "wiring" behind live-coding and algorave setups—connecting **Emacs**, **BEAM (Elixir / LFE / Erlang)**, **MIDI/audio tools** (such as `minimidio`), and physical rigs (Propeller P1 synths, AVR triggers, Eurorack DACs, DMX/LEDs).

---

## 1. Why SRR in a Live-Coding Rig?

Live-coders already have great tools for soft-synths (SuperDirt/OSC, Tidal, Overtone, Extempore), but talking to **raw microcontrollers and custom hardware** usually devolves into brittle ad-hoc serial parsers or one-off MIDI-to-UART hacks:

- **Control-plane determinism:** `REQUEST`/`REPLY` gives explicit backpressure and error reporting when configuring a device, while `PULSE` gives zero-reply, fire-and-forget note/clock triggers.
- **Tiny wire footprint:** `4-byte` Compact SRR frames fit on 8-bit MCUs (`10 B` for a pin/trigger write); `32-byte` Full SRR frames drive multi-cog/DSP targets like `SIDcog` on Propeller P1 or `sid_emu` over UDP.
- **Failure isolation:** If a USB cable gets bumped on stage, an OTP-supervised SRR Gateway restarts the link or falls back to a local emulator without crashing your live-coding buffer.

---

## 2. Emacs, LFE, and Timing-Safe Gateways

There are three non-clumsy ways Emacs can drive SRR hardware:

1. **Emacs + LFE / Elixir on the BEAM (`inferior-lfe` / `inf-elixir`):**
   - **LFE (Lisp Flavored Erlang)** runs natively on the BEAM, meaning S-expressions evaluated in Emacs can call `srr_wire` directly alongside MIDI/audio libraries like `minimidio`—with zero FFI boundary between LFE, Erlang, and Elixir.
   - BEAM processes own the **musical clock and device supervision**, avoiding single-threaded Elisp GC pauses during tight arpeggios or clock ticks.
2. **Emacs `make-process` → SRR Gateway (S-expression Pipe):**
   - Like TidalCycles talking to `ghci`/`SuperDirt`, Emacs stays the symbolic live-coding editor, streaming S-expression pattern updates (`(:pulse 0x50 0x06 ...)` / `(:pattern ...)`) over `make-process` stdin/stdout to a C or BEAM SRR Gateway that schedules `srr_pulse` frames accurately.
3. **Emacs Dynamic Module (`emacs-module.h` → `srr-emacs.so`):**
   - Because `srr_wire.c`, `srr_udp.c`, and `srr_serial.c` are small, dependency-free C99, a thin dynamic module can expose `(srr-connect ...)`, `(srr-pulse ...)`, and `(srr-send ...)` directly to Elisp for ad-hoc queries and triggers without an external daemon.

---

## 3. Self-Describing SRR Gateways ("Articulating Capabilities")

Right now, `OP_IDENTIFY` (`0x0014`) in `srr_sid.h` returns 4 raw bytes (`[backend, chips, voices, ntsc]`). Generalized into a well-known **SRR Meta Service** (e.g., `service_id = 0x0000`, `OP_LIST_SERVICES` / `OP_DESCRIBE`), an **SRR Gateway** can articulate what attached hardware can do:

- **Services & Operations:** `0x0050` (`sid0`) → `note_on`, `note_off`, `set_filter`, `write_reg`
- **Typed Arguments & Safe Ranges:**
  - `sid0/note_on(voice: u8[0..2], note: u8[0..127], wave: enum[tri,saw,pulse,noise], pw: u12[0..4095], ad: u8, sr: u8)`
  - `avr_io/pwm_write(pin: u8[2..13], duty: u8[0..255])` *(the device itself declares pins `0..1` off-limits)*
- **Transport Hints:** `supports_pulse: true`, `profile: :compact | :full`, `max_payload: 16`

### What This Unlocks in Emacs & LFE
Once Emacs or LFE can query `DESCRIBE` on connect:
1. **Auto-generated Lisp/LFE DSL:** Dynamically bind `(sid0/note-on 0 60 :pulse)` or `(avr/pwm 9 128)` with generated docstrings and range validation before bytes hit the wire.
2. **Live `eldoc` & Completion (`corfu` / `company`):** Typing `(sid0/set-filter ...)` shows `cutoff (0..2047) res (0..15) mode (lp|bp|hp)` in the minibuffer straight from the connected gateway.
3. **Dynamic `transient` Control Palettes:** `M-x srr-panel` can build live sliders and toggles for whichever SRR devices are plugged in that night.

---

## 4. Open Questions for Comment

If you live-code in Emacs, LFE, Tidal, or SuperCollider and have opinions, feedback is very welcome:
1. **Manifest encoding at the gateway:** Would you prefer S-expressions, CBOR, or a tiny binary TLV (with gateway translation to S-expr/JSON)?
2. **Clock & jitter boundary:** Should SRR carry *only* event/parameter updates (`srr_pulse` / `WRITE_BATCH`) while a dedicated clock/step-sequencer lives in the gateway or MCU?
3. **Bridging with existing rigs:** What would make an SRR ↔ MIDI (`minimidio`) or SRR ↔ OSC bridge genuinely ergonomic during a live set?
