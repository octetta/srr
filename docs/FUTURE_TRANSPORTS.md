# Future-Facing Transport Speculation

> **Status:** Speculative design notes (not implemented).  
> This document explores physical buses, OS/IPC primitives, and host interfaces where SRR's **Send / Receive / Reply + Pulse** contract and **Compact (`4 B`) / Full (`32 B`)** wire profiles could live cleanly—and where bus physics pushes back.

---

## 1. Bluetooth

- **Bluetooth Classic (SPP / RFCOMM):** **Drop-in fit.** RFCOMM exposes a serial byte stream, so `srr_wire` (COBS + CRC-16 + `0x00`) works unchanged.
- **BLE GATT (NUS / custom characteristics):** **Good fit *specifically* with the 4-byte Compact profile.**
  - Classic BLE 4.0 has a **20-byte** ATT payload limit (`23 B` MTU − `3 B` header). A 32-byte Full SRR header forces multi-packet fragmentation on small RPCs, whereas a `6 B` Compact frame (`4 B` header + `2 B` CRC) leaves **14 bytes** of payload in a single BLE notification/write (or `4 B` + payload when relying on BLE's link-layer CRC without COBS).
- **BLE L2CAP CoC (Connection-Oriented Channels):** **Ideal fit.** Packet-framed with credit-based flow control and larger SDUs, allowing raw `[header][payload]` without COBS.

---

## 2. USB Stack

- **USB CDC-ACM (Virtual Serial):** Already works out of the box.
- **USB HID (64-byte Interrupt Reports):** **Strong fit for Compact SRR.**
  - HID requires **no custom kernel drivers** on Linux, macOS, or Windows and delivers fixed 64-byte packetized transfers. A Compact SRR frame (`4 B` header + payload + CRC) fits comfortably in a single 64-byte report—useful for driverless RP2040/STM32/AVR control panels.
- **USB Bulk (`libusb` / WinUSB / WebUSB):** **Clean fit.** Bulk transfers preserve message boundaries and include hardware USB CRC-16, allowing raw `[header][payload]` frames without COBS directly from C, BEAM, or a browser (`WebUSB`).
- **USB Isochronous (Audio/Video):** **Poor fit.** Unacknowledged continuous streaming belongs on a separate data plane, while SRR belongs on an HID or Control endpoint alongside it.

---

## 3. SPI & I²C (Board-Level Buses)

Both buses are **master-clocked** (a peripheral cannot transmit unless the master clocks the bus), which shapes how `REPLY` and `PULSE` work:

- **I²C:** **Works with polling or an `INT` GPIO pin.**
  - The master writes a Compact SRR request (`START` + addr + `[4B hdr + payload + CRC]` + `STOP`), then either polls a status register or waits for the peripheral's `INT` line to assert before issuing an I²C read for the `REPLY` or `PULSE`.
  - Without an `INT` pin, unsolicited `srr_pulse` from peripheral → master requires master polling.
- **SPI:** **Fastest board-level fit (two-phase `CS` + `DRDY`/`INT`).**
  - `CS` (Chip Select) naturally delimits frames, so **COBS is unnecessary**.
  - Because `MOSI` and `MISO` shift simultaneously, the master clocks out the request in `CS` assertion #1, and once the peripheral asserts `DRDY` (or after a fixed turnaround), clocks out the `REPLY` in `CS` assertion #2. That two-phase transaction maps cleanly onto `srr_tiny` (`126 B` RAM).

---

## 4. Other OS / IPC / Bus Mechanisms

- **CAN-FD (64-byte frames):** Classic CAN (`8 B`) is too tight for SRR without ISO-TP segmentation, whereas **CAN-FD (`64 B`)** fits a Compact SRR frame (`4 B` header + up to `58 B` payload + `2 B` CRC) inside a **single** bus frame.
- **Linux Shared Memory + `eventfd` / `memfd_create`:** For Tier 2 host IPC when `~21 µs` Unix Domain Socket `sendmsg` is still too slow—ring-buffered mailboxes in `shm` with `eventfd` wakeups provide sub-microsecond cross-process SRR.
- **AMP / Coprocessor Mailboxes (`rpmsg` / `virtio` on SoCs like i.MX8 / STM32MP1 / BeagleBone PRU):** SRR's `service_id`/`operation_id` and single-winner request/reply semantics map closely onto `rpmsg` endpoints (analogous to `srr_p1_hub_t` on the Propeller P1).
- **WebSerial / WebUSB:** Enables browsers to exchange binary SRR frames directly with microcontrollers without a local relay daemon.

---

## 5. AtomVM (`ESP32`, `RP2040 Pico`, `STM32`)

AtomVM runs a compact BEAM VM on 32-bit MCUs (`264–520 KB` SRAM) where full Nerves/Linux doesn't fit—making it a natural partner for SRR:

- **Host BEAM ↔ AtomVM without Erlang Distribution:** Full Erlang Distribution is heavy over UART or lossy Wi-Fi UDP. Running `SRR.Wire` (`4 B` Compact or `32 B` Full) over AtomVM's UART or `:gen_udp` lets an AtomVM node participate as a clean, supervised SRR endpoint or client using standard bitstring pattern matching.
- **AtomVM ↔ Real-Time C Tasks on the Same Chip:** Keep hard-real-time audio/motor/sensor loops in C (`srr_esp32` / `srr_embedded` on Core 1 / FreeRTOS), and let AtomVM Elixir processes send `REQUEST` / `PULSE` control-plane commands across a thin AtomVM Port/NIF.
- **AtomVM as Edge Controller for 8-Bit Slaves:** An ESP32 running AtomVM over Wi-Fi can talk `srr_tiny` over UART to an ATmega328P or Propeller P1 `SIDcog`.

---

## Summary Rule of Thumb

Wherever a link provides **discrete packets or a byte stream** and needs **small control-plane RPCs + async pulses** without dynamic heap allocation, SRR fits naturally. Where it does *not* fit is unacknowledged bulk media streaming or unassisted slave-push over master-only buses (I²C/SPI without `DRDY`/`INT`).
