# SRR Wire Protocol & Conformance Specification

Byte Order: Little-Endian

SRR defines two binary framing formats:
1. **24-byte IPC Stream Header (`src/srr_proto.h`)** — for kernel-managed Unix Domain Sockets and Windows Named Pipes.
2. **Device Wire Framing (`include/srr/srr_wire.h`)** — for UART/serial, USB CDC, and UDP, with both a **32-byte Full header** and a **4-byte Compact header** (COBS + `0x00` delimiter for streams, or raw `[header][payload][CRC-16]` for UDP datagrams).

---

## 1. IPC vs. Device Wire Comparison

| Dimension | 24-Byte IPC Header (`srr_proto.h`) | 32-Byte Full Wire (`srr_wire.h`) | 4-Byte Compact Wire (`srr_wire.h`) |
|---|---|---|---|
| **Primary Domain** | Local OS IPC | Microcontrollers, serial, UDP | 8-bit MCUs (e.g., AVR ATmega328P) |
| **Transports** | Unix Domain Sockets, Win32 Named Pipes | UART, USB CDC, RS-485, UDP | UART, USB CDC, stdio Port |
| **Header Size** | 24 bytes | 32 bytes + 2-byte CRC-16 | 4 bytes + 2-byte CRC-16 |
| **Boundary Delimiting** | Stream `payload_len` | COBS + `0x00` (or UDP datagram) | COBS + `0x00` |
| **Routing / Addressing** | Socket path / pipe name | 16-bit `service_id`, `operation_id` | 8-bit `service_id`, `operation_id` (`0..255`) |
| **Transaction ID** | 64-bit `trans_id` | 64-bit `trans_id` | Low 8 bits (`trans_id & 0xFF`, max 128 in-flight) |

---

## 2. 24-Byte IPC Frame Layout (`srr_frame_header_t`)

```text
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                    Magic: 0x53525231 ("SRR1")                 |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|          Version (1)          |        Message Type           |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                         Flags (0)                             |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                                                               |
+                    Transaction ID (64-bit)                    +
|                                                               |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                        Payload Length                         |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                   Payload Bytes (Length bytes) ...            |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

---

## 3. 32-Byte Full Wire Frame Layout (`srr_wire_header_t`)

```text
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                    Magic: 0x53525231 ("SRR1")                 |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|          Version (1)          |        Message Type           |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|             Flags             |          Service ID           |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|          Operation ID         |           Reserved            |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                          Session ID                           |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                                                               |
+                    Transaction ID (64-bit)                    +
|                                                               |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                        Payload Length                         |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                   Payload Bytes (Length bytes) ...            |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|            CRC-16             |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

| Offset | Field | Type | Description |
|:---:|---|:---:|---|
| 0 | `magic` | `uint32_t` | `0x53525231` (`"SRR1"`) |
| 4 | `version` | `uint16_t` | `1` |
| 6 | `msg_type` | `uint16_t` | `1..7` (`HELLO`, `REQUEST`, `REPLY`, `ERROR`, `PULSE`, `CANCEL`, `GOODBYE`) |
| 8 | `flags` | `uint16_t` | Flags / error code |
| 10 | `service_id` | `uint16_t` | Target service (`0..65535`) |
| 12 | `operation_id` | `uint16_t` | Operation within service (`0..65535`) |
| 14 | `reserved` | `uint16_t` | `0` |
| 16 | `session_id` | `uint32_t` | Link session ID (reboot/reconnect detection) |
| 20 | `trans_id` | `uint64_t` | Transaction correlation ID |
| 28 | `payload_len` | `uint32_t` | Byte length of payload |
| 32 | `payload` | `uint8_t[]` | Opaque application payload |
| 32+L | `crc16` | `uint16_t` | CRC-16-CCITT (False) over bytes `0..(32+L-1)` |

---

## 4. 4-Byte Compact Wire Frame Layout

For byte-constrained links (e.g., 8-bit AVR UART), the compact profile shrinks the unencoded header from **32 B to 4 B** (minimum frame `6 B` vs `34 B` before COBS). Dual-profile receivers discriminate on decoded **byte 0**:
- `0x31`: Full profile (`"SRR1"` LE starts with `'1' = 0x31`)
- `0xA1..0xA7`: Compact profile (`0xA0 | msg_type` for `msg_type` in `1..7`; `0xA0` and `0xA8..0xAF` are rejected)

```text
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
| 0xA0|msg_type |  service_id   | operation_id  | trans_id[7:0] |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                   Payload Bytes (0..N bytes) ...              |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|            CRC-16             |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

- `service_id` and `operation_id` must be in `0..255` (compact encoders reject `>= 256`).
- Compact `ERROR` carries the 8-bit error code as a 1-byte payload (`[err_code]`), mapped back to `flags` on decode.
- Servers reply in the same profile the incoming request used.

---

## 5. COBS Framing & CRC-16-CCITT

- **COBS (Serial / UART / stdio streams):** Every `[header][payload][CRC-16]` packet on a byte stream is COBS-encoded and terminated with `0x00`. Zero bytes never appear inside a valid packet, allowing arbitrary chunking (`HUNT` -> `COLLECT` until `0x00` -> `DECODE` -> `VERIFY CRC` -> `DISPATCH`).
- **UDP Datagrams (`srr_udp`):** UDP already preserves packet boundaries, so datagrams are sent **raw without COBS or `0x00`**: `[32-byte header][payload][2-byte CRC-16 LE]`.
- **Endianness & CRC-16-CCITT (False):** All multi-byte integers (`magic`, `version`, `msg_type`, `flags`, `service_id`, `operation_id`, `session_id`, `trans_id`, `payload_len`, and `crc16`) are **little-endian** (least-significant byte first). CRC-16 uses polynomial `0x1021`, initial value `0xFFFF`, no reflection, no XOR-out.
  - `"123456789"` -> `0x29B1`
  - `"SRR1"` -> `0x1426`

Canonical cross-language test vectors live in `tests/vectors.json` and `tests/conformance/vectors.json`, verified by `make test-conformance` (C, Python, Perl, Go, Node.js, Ruby, PHP) and `srr_wire` ExUnit tests.

---

## 6. Byte-by-Byte Walkthroughs (For Non-C Implementers)

All examples below are verified against `SRR.Wire` and `srr_wire.c`:

### A. Compact Serial Request: `GPIO_WRITE(pin=13, val=1)` (`10 bytes` on wire)
1. **Header + Payload (`6 B`):**
   - `A2` (`0xA0 | 2` = `REQUEST`)
   - `01` (`service_id = 1`)
   - `03` (`operation_id = 3`)
   - `01` (`trans_id & 0xFF = 1`)
   - `0D 01` (`payload = [13, 1]`)
2. **Append CRC-16 (`2 B`, little-endian):** `crc16(A2 01 03 01 0D 01) = 0x04B8` -> `B8 04`
3. **COBS + `0x00` delimiter (`10 B` total):**
   ```text
   09  A2 01 03 01  0D 01  B8 04  00
   ^   └─4B hdr──┘  └─pl┘  └crc┘  └delimiter
   └─ COBS code (9 bytes follow before implicit zero)
   ```

### B. Full Serial Request: `PING` (`36 bytes` on wire)
- `service_id = 1`, `operation_id = 1`, `session_id = 1`, `trans_id = 1`, `payload = <<>>`:
  ```text
  06 31 52 52 53 01 02 02 01 01 02 01 02 01 01 01 02 01 01 01 02 01 01 01 01 01 01 01 01 01 01 01 03 14 4F 00
  ```
  Notice `31 52 52 53` is `"SRR1"` (`0x53525231` little-endian) after COBS encodes the zeros inside the 32-byte header.

### C. UDP Datagram: `SID WRITE_REG(0x18, 0x0F)` (`36 bytes`, no COBS)
- `service_id = 0x0050`, `operation_id = 1`, `session_id = 1`, `trans_id = 1`, `payload = <<0x18, 0x0F>>`:
  ```text
  31 52 52 53  01 00  02 00  00 00  50 00  01 00  00 00  01 00 00 00  01 00 00 00 00 00 00 00  02 00 00 00  18 0F  0F D9
  └─"SRR1"──┘  └ver┘  └REQ┘  └flg┘  └svc┘  └─op┘  └res┘  └─session─┘  └───────trans_id────────┘  └─plen=2──┘  └─pl─┘  └CRC─┘
  ```
