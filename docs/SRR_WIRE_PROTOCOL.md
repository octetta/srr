# SRR Wire Protocol Specification

Version: 1.0  
Status: Implementation Specification  
Byte Order: Little-Endian  

---

## 1. Overview & Framing

The SRR Wire Protocol transmits structured Send/Receive/Reply transactions across byte-stream transports (UART serial, USB CDC, sockets, pipes).

### 1.1 Framing Mechanism: COBS
To ensure robust synchronization over noisy streams without escaping overhead:
1. Every frame payload (header + application payload + CRC) is encoded using **Consistent Overhead Byte Stuffing (COBS)**.
2. The encoded frame is terminated by a single **zero-byte delimiter (`0x00`)**.
3. A zero byte *never* appears inside a valid COBS-encoded packet. Receiving `0x00` immediately signals end-of-frame.

```text
+-----------------------------------+------+
|    COBS-Encoded Frame Payload     | 0x00 |
+-----------------------------------+------+
```

---

## 2. Unencoded Frame Structure

Before COBS encoding (and after COBS decoding), the frame layout is:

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

### 2.1 Header Fields

| Offset | Field | Type | Description |
|:---:|---|:---:|---|
| 0 | `magic` | `uint32_t` | Constant `0x53525231` (ASCII `"SRR1"`) |
| 4 | `version` | `uint16_t` | Protocol version (currently `1`) |
| 6 | `msg_type` | `uint16_t` | Message type identifier |
| 8 | `flags` | `uint16_t` | Reserved flags (must be `0`) |
| 10 | `service_id` | `uint16_t` | Target/originating service identifier |
| 12 | `operation_id` | `uint16_t` | Operation identifier within service |
| 14 | `reserved` | `uint16_t` | Reserved padding (must be `0`) |
| 16 | `session_id` | `uint32_t` | Link session ID (detects reboot/reconnect) |
| 20 | `trans_id` | `uint64_t` | Unique transaction correlation ID |
| 28 | `payload_len` | `uint32_t` | Byte length of payload following header |
| 32 | `payload` | `uint8_t[]` | Opaque application payload |
| 32+L | `crc16` | `uint16_t` | CRC-16-CCITT computed over bytes 0 to (32+L-1) |

Total unencoded header size = **32 bytes** + **2 bytes CRC** = 34 bytes minimum frame.

---

## 3. Message Types (`srr_msg_type_t`)

```c
typedef enum {
    SRR_MSG_HELLO    = 1, /* Capability negotiation / session setup */
    SRR_MSG_REQUEST  = 2, /* Synchronous request */
    SRR_MSG_REPLY    = 3, /* Synchronous successful reply */
    SRR_MSG_ERROR    = 4, /* Synchronous error reply */
    SRR_MSG_PULSE    = 5, /* Asynchronous one-way notification */
    SRR_MSG_CANCEL   = 6, /* Best-effort transaction cancellation */
    SRR_MSG_GOODBYE  = 7  /* Orderly session shutdown */
} srr_msg_type_t;
```

---

## 4. Integrity Verification: CRC-16-CCITT

- **Algorithm:** CRC-16-CCITT (False)
- **Polynomial:** `0x1021` ($x^{16} + x^{12} + x^5 + 1$)
- **Initial Value:** `0xFFFF`
- **Input Reflected:** No
- **Result Reflected:** No
- **XOR Output:** `0x0000`

### Known Test Vectors
- String `"123456789"` $\rightarrow$ CRC = `0x29B1`
- String `"SRR1"` $\rightarrow$ CRC = `0x1426`

---

## 5. Streaming Parser & Chunk Invariance

A parser must accept bytes arriving across arbitrary chunk boundaries:
- A single byte per `read()` call.
- Half a frame per call.
- Multiple frames in a single call.

### Parser State Machine
1. **`HUNT`:** Scanning for start of frame (discarding noise until previous delimiter).
2. **`COLLECT`:** Accumulating incoming bytes into buffer until `0x00` delimiter is reached.
3. **`DECODE`:** Decoding COBS in-place.
4. **`VERIFY`:** Validating CRC-16. If invalid, frame is dropped.

---

## 6. Compact Profile (4-Byte Header)

The **Compact profile** reduces per-frame header overhead from **32 bytes to 4 bytes** for bandwidth- and RAM-constrained links (such as 8-bit AVR UARTs) while remaining 100% interoperable on the same wire with the full 32-byte header.

### 6.1 Design Decisions (Ambiguity Resolutions)
1. **Valid message types:** Only `msg_type` values `1..7` (`0xA1..0xA7`) are valid compact discriminators. Byte `0xA0` (`msg_type == 0`) or `0xA8..0xAF` MUST be rejected as malformed.
2. **ID range (`service_id`, `operation_id`):** Both IDs MUST be `< 256` (`0..255`). Encoders MUST NOT silently truncate IDs `>= 256`; a compact encoder MUST fail (return `0` / error), and a dual-profile sender MAY fall back to the full 32-byte profile when an ID `>= 256` is used.
3. **`ERROR` code representation:** On the wire, a compact `SRR_WIRE_ERROR` frame carries the 8-bit error code as a **1-byte payload** (`[err_code]`). When encoding `SRR_WIRE_ERROR` in compact mode with `payload_len == 0`, the encoder emits `[flags & 0xFF]` as that 1-byte payload. On decode, the receiver populates `flags = payload[0]` and sets `payload_len = 0` so upper layers see the same header semantics as the full profile (if a compact `ERROR` arrives with 0 payload bytes, `flags` defaults to `0`).
4. **Decoded header synthesis:** Receivers decoding a compact frame synthesize `magic = SRR_WIRE_MAGIC` (`0x53525231`), `version = SRR_WIRE_VERSION` (`1`), `reserved = 0`, `session_id = 0`, `flags = 0` (except `ERROR`), and `trans_id = byte3` (`0..255`).
5. **Transaction ID widening & window:** A compact sender transmits `trans_id & 0xFF` and tracks outstanding requests in a pending map keyed by that 8-bit ID (max **128** outstanding). A sender MUST NOT issue a new request whose `trans_id & 0xFF` collides with an in-flight request.
6. **Profile selection:** Servers reply in the same profile the incoming request used (no handshake needed). One-way `PULSE` frames use the sender's configured profile.

### 6.2 Wire Discriminator
After COBS decoding, receivers inspect **byte 0**:
- `0x31`: **Full profile** (little-endian `"SRR1"` magic `0x53525231` starts with `'1'` = `0x31`).
- `0xA1..0xA7`: **Compact profile** (`0xA0 | msg_type` for `msg_type` in `1..7`).
- Any other first byte MUST be rejected as malformed.

Receivers supporting dual-profile operation MUST accept both discriminators on the same stream.

### 6.3 Compact Frame Layout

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

| Offset | Field | Type | Description |
|:---:|---|:---:|---|
| 0 | `tag_type` | `uint8_t` | `0xA0 \| msg_type` (`0xA1..0xA7`) |
| 1 | `service_id` | `uint8_t` | Service ID (`0..255`) |
| 2 | `operation_id` | `uint8_t` | Operation ID (`0..255`) |
| 3 | `trans_id_lo` | `uint8_t` | Low 8 bits of transaction ID (`trans_id & 0xFF`) |
| 4 | `payload` | `uint8_t[]` | Application payload (`L = decoded_len - 4 - 2`); for `ERROR`, 1-byte error code |
| 4+L | `crc16` | `uint16_t` | Little-endian CRC-16-CCITT (False) over bytes `0..(4+L-1)` |

Total unencoded header size = **4 bytes** + **2 bytes CRC** = **6 bytes** minimum frame (vs. 34 bytes in the full profile). COBS encoding and trailing `0x00` delimiter are identical to Section 1.1.
5. **`DISPATCH`:** Parsing header fields and delivering to SRR core.
