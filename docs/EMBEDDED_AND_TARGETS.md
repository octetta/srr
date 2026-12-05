# SRR Embedded Profiles & Targets

This guide covers SRR's zero-heap embedded profiles, measured microcontroller budgets, Propeller P1 multi-cog architecture, and host simulators.

---

## 1. Profile Comparison Matrix

| Profile | Target Platforms | Concurrency Model | Dynamic Heap | Static RAM | Code Size (`.text`) | Max Payload |
|---|---|---|:---:|:---:|:---:|:---:|
| **Full** | Linux, macOS, Windows | `pthread` / Win32 | Dynamic (`malloc`) | ~14 KB | ~18 KB | Configurable |
| **Compact** | RP2040 Raspberry Pi Pico | Cooperative main-loop | **Zero** | ~2 KB | ~4.1 KB | 512 B |
| **Tiny** | AVR ATmega328P (Arduino) | Cooperative main-loop | **Zero** | `337 B` default / `126 B` compact-only | `4828 B` default / `2542 B` compact-only | 32 B (16 B trimmed) |
| **RTOS** | ESP32 (ESP-IDF) | FreeRTOS tasks/mutexes | FreeRTOS Init Heap | ~8 KB | ~2.7 KB | Configurable |
| **Multi-Cog** | Parallax Propeller P1 | 8-Cog Hub RAM mailbox | **Zero** | ~1.1 KB Hub RAM | ~2.5 KB | 64 B |

---

## 2. AVR Tiny Profile (`srr_tiny.h` / `srr_tiny.c`)

### Measured Footprint (`avr-gcc 7.3.0 -mmcu=atmega328p -Os -fstack-usage`)
- **Default Dual-Profile (`32 B` payload, `4` services, client+server):** `337 B` endpoint (`+8 B` `s_next_tid`), `252 B` peak stack, `4828 B` flash (`srr_wire + srr_tiny`).
- **Server-Only Dual (`-DSRR_TINY_SERVER_ONLY -DSRR_TINY_MAX_PAYLOAD=16 -DSRR_TINY_MAX_SERVICES=1`):** `210 B` endpoint, `252 B` peak stack, `3688 B` flash.
- **Server-Only + Compact-Only (`+ -DSRR_WIRE_COMPACT_ONLY`):** **`126 B`** endpoint, **`173 B`** peak stack, **`2542 B`** library flash (`4122 B` flash / `310 B` globals for the complete Arduino Uno sketch in [`octetta/srr-beam-avr`](https://github.com/octetta/srr-beam-avr)).

### Field Notes
1. **Single outstanding client request:** `srr_tiny_begin_request()` returns `0` if a transaction is already pending.
2. **Use ISR-backed `Serial` (or a UART RX ring buffer):** Drain `Serial.available()` / `Serial.read()` into `srr_tiny_feed_byte()`.
3. **Protect UART pins D0/D1:** Reject digital/PWM operations on pins `0` and `1` so GPIO commands don't corrupt the serial link.
4. **Uno/Nano DTR auto-reset:** Opening USB serial resets the AVR (~1.5–2 s bootloader); host clients should retry `PING` on open (`dtr_wait: true` in `srr_wire`).

---

## 3. RP2040 Pico (`srr_embedded.h`) & ESP32 (`srr_esp32.h`)

- **RP2040 Pico (`srr_embedded.h`):** Caller-supplied static `rx`, `dec`, `tx`, and `rep` buffers; stream UART/USB-CDC bytes via `srr_endpoint_feed_byte()`. See `examples/pico/` for the host simulator (`pico_device_sim` + `pico_host_cli`).
- **ESP32 (`srr_esp32.h`):** FreeRTOS UART worker task + `tx_mutex` + per-request `reply_sem`. On Linux/macOS host builds, `src/srr_esp32.c` compiles against POSIX `pthread` + `pipe` for Valgrind/ASan verification (`tests/test_srr_esp32.c`).

---

## 4. Parallax Propeller P1 Multi-Cog (`srr_p1_hub.h` & `examples/p1_spin/`)

The Propeller P1 (P8X32A) has 8× 32-bit Cogs (2 KB local Cog RAM each), 32 KB shared Hub RAM, and 8 hardware lock bits with no OS or interrupts.

- **C Hub Mailbox (`include/srr/srr_p1_hub.h`, `src/srr_p1.c`):** `srr_p1_hub_t` (~1.1 KB Hub RAM) pairs a UART I/O Cog (`srr_p1_io_cog_step()`) with worker Cogs (`srr_p1_worker_claim()`, `srr_p1_worker_reply()`, `srr_p1_emit_pulse()`).
- **Spin + PASM SID Firmware (`examples/p1_spin/`):** `SRR_MultiSID_Server.spin` and `SRR_SID_Server.spin` run `FullDuplexSerial.spin` (115200 baud) and `SIDcog.spin` (MOS 6581 synthesis on audio pins), exposing `SRR_SVC_SID` (`0x0050..0x0055`) over SRR Wire (`OP_WRITE_REG`, `OP_WRITE_BATCH`, `OP_WRITE_DUMP`, `OP_RESET`, `OP_READ_REGS`, `OP_IDENTIFY`). See [`octetta/srr-beam-p1`](https://github.com/octetta/srr-beam-p1) for the Elixir/Web UI + local `miniaudio` emulator.
