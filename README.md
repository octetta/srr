# SRR: Synchronous Message Passing for Portable Concurrent Systems

> **One Send / Receive / Reply + Pulse contract:** A small C99 library for passing framed messages across threads, local OS processes, UDP, and microcontroller serial links.

---

## Why SRR? The Problem with Standard IPC

Every systems engineer eventually encounters the same fragmented nightmare when building real-world concurrent or embedded systems:

1. **Raw OS IPC (Unix Sockets, Pipes, FIFOs) is low-level and brittle:**
   - They are **unframed byte streams**. You must write manual length-prefix framing, delimiter parsing, and partial `read()`/`write()` loops just to get a message through safely.
   - They have **no built-in request/reply correlation**. If multiple threads or requests share a descriptor, responses get interleaved.
   - **Timeout races cause silent data corruption:** If your client times out waiting for a reply, the server's delayed response stays in the socket buffer. Your next request's `read()` receives the *stale reply from the previous transaction*.
   - Windows Named Pipes and Unix Sockets share zero API commonality, forcing dual implementations for cross-platform software.

2. **Heavyweight RPC (gRPC, ZeroMQ, MQTT) cannot go where you need them:**
   - **gRPC** requires HTTP/2, C++, OpenSSL, and megabytes of runtime footprint. It cannot run on microcontrollers like an RP2040 Pico or an ESP32, let alone an 8-bit AVR with 2 KB of total RAM.
   - **ZeroMQ** is fast on Linux, but its REQ/REP state machine notoriously locks into unrecoverable EFSM states if you send out-of-order, relies on dynamic heap allocation, and has zero bare-metal embedded support.
   - **MQTT / Message Brokers** require running an external daemon and add 10–50 ms of network broker hops to tasks that should take microseconds.

3. **Microcontrollers are forced into custom ad-hoc protocols:**
   - Every microcontroller project invents its own fragile binary packet structure over UART or SPI. Host software then needs custom parsers, separate timeout handling, and brittle glue code.

---

## The SRR Solution: One Contract from Threads to Silicon

Inspired by the proven microkernel message-passing architecture of QNX, SRR modernizes Send / Receive / Reply into a standalone, portable C99 library:

* **Symmetric Mental Model:** Call `srr_send()` from a C thread, a Python script, or an Erlang actor; answer with `srr_reply()` from a background Linux daemon or a cooperative loop on an Arduino. The semantics, framing, and error codes are identical.
* **Deterministic Single-Winner State Machine:** A transaction completes exactly once. If a timeout fires, any subsequent late reply is discarded cleanly—it will never corrupt future transactions. Disconnections immediately unblock pending callers without deadlocks.
* **Zero Heap on Bare Metal:** The embedded profiles operate entirely on statically allocated memory buffers. On ATmega328P (`avr-gcc -Os`), the AVR Tiny profile uses `337 B` static RAM (`210 B` server-only `16B/1-svc`, **`126 B` with `-DSRR_WIRE_COMPACT_ONLY`**), `173 B` peak call-chain stack (`-fstack-usage`), and `~4.8 KB` flash (`~3.7 KB` server-only, **`2542 B` compact-only**).
* **Microsecond Local Latency:** Measured on Linux x86_64 (`-O3`): **~7.6 µs** median in-process round-trip (~340k ops/s multi-threaded), **~21.5 µs** over Unix Domain Sockets, and **~50 ns** queue-full rejections.

---

## SRR vs Alternatives at a Glance

| Feature | Raw Unix Sockets / Pipes | Go Channels (`chan`) | ZeroMQ (REQ/REP) | gRPC | **SRR (Send/Receive/Reply)** |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Communication Scope** | OS processes only | Single Go process only | Multi-process / Network | Network / Cloud | **Threads, Processes & Microcontrollers** |
| **Message Framing** | ❌ Raw byte stream | ✅ In-memory objects | ✅ Framed messages | ✅ HTTP/2 Framed | **✅ Built-in COBS & 32B Wire Header** |
| **Two-Way Request-Reply** | ❌ Manual correlation IDs | ⚠️ Manual reply channel plumbing | ⚠️ Strict lock-step | ✅ Stream multiplexing | **✅ First-class atomic primitive** |
| **Timeout Stale-Reply Safety** | ❌ Leaves stale data in buffer | ⚠️ Leaks goroutines if abandoned | ❌ Socket breaks on desync | ✅ Stream cancellation | **✅ Atomic single-winner discard** |
| **Runs on Bare-Metal Microcontrollers** | ❌ OS only | ❌ Requires Go runtime & GC | ❌ Requires OS & heap | ❌ Massive footprint | **✅ Yes (Zero heap, 126–337 B RAM)** |
| **Memory Allocation** | Kernel buffers | Heap allocated (`make`) | Dynamic (`malloc`) | Heavy dynamic heap | **Zero-Heap Profiles available** |
| **In-Process Thread Performance** | ❌ Socket overhead | ✅ Fast (runtime channel) | ⚠️ `inproc://` (heap heavy) | ❌ Inefficient | **✅ Direct pointer exchange (~7.6 µs)** |
| **Cross-Language Interoperability** | Manual byte parsing | ❌ Go language only | C/C++ bindings | Polyglot (heavy codegen) | **✅ C, Go, Python, Erlang, Node, etc.** |
| **Telemetry / One-Way Events** | ❌ Ad-hoc packet | ⚠️ Non-blocking send | ⚠️ PUB/SUB socket | ⚠️ Unary RPC | **✅ Native `srr_pulse()` (4B code, 8B val)** |
| **Binary / Runtime Footprint** | System libc | ~2-10 MB Go runtime | ~2.5 MB C++ lib | ~15+ MB runtime | **~18 KB (Host) / ~4 KB (AVR)** |

---

### What About Go Channels?

Many programmers love Go because passing messages through channels (`ch <- msg`) avoids the nightmare of mutex locks and shared-memory race conditions. 

SRR shares that same clean philosophy, and extends it across boundaries where Go channels stop:

1. **Go channels are one-way:** If you want a worker to reply back to you in Go, you have to manually invent a request struct that carries a second channel just for the response (`type Request struct { data string; replyChan chan string }`). In SRR, **two-way Request-Reply is the fundamental atomic building block**—the client calls `srr_send()`, the server answers with `srr_reply(req, ...)`, and correlation is handled automatically.
2. **Go channels cannot leave your program:** A Go channel only exists inside one running Go program. You cannot send a Go channel across an OS process, to a Python script, or over a USB cable to a microcontroller. As soon as your architecture leaves that single Go binary, you are forced to throw away channels and set up gRPC, HTTP, or custom byte parsers.
3. **SRR gives you message passing everywhere:** The exact same Send / Receive / Reply code you use between C threads works across separate processes, across programming languages (via native Go, Python, Perl, and Erlang adapters), and down a serial wire to an 8-bit Arduino with zero heap memory.

---

### Why This Wire Format & Zero Dogma (For Polyglot Systems)

Why define a fixed binary header instead of using JSON, Protobuf, or an actor framework? Because **every alternative imposes an assumption on the smallest node**:

- **Zero codegen / zero parser tax:** A fixed-offset `32 B` Full or `4 B` Compact header decodes in a single Elixir bitstring match or Python `struct.unpack`—no `.proto` compiler, no JSON tokenizer, and no dynamic heap on an 8-bit MCU.
- **Zero payload dogma:** SRR specifies the *envelope* (`type`, `service_id`, `operation_id`, `trans_id`, `CRC-16`) and leaves the payload completely opaque—send 2 raw bytes to an ATmega328P, 25 SID registers to a Propeller P1, a C struct over Unix sockets, or JSON/CBOR between Python and Go.
- **Transport-honest framing:** OS IPC (`24 B` header) skips COBS/CRC because the kernel already frames and protects local streams; UDP (`32 B` + `CRC-16`) skips COBS because datagrams already have packet boundaries; serial/UART adds COBS + `0x00` because byte streams lose boundaries and pick up line noise.
- **Zero runtime dogma:** Share the interaction contract (`Send / Receive / Reply + Pulse`) without forcing OTP onto C or an RTOS onto Elixir.

---

## The 4 Physical Tiers: Run It Anywhere

The exact same Send / Receive / Reply code and error contracts operate across four distinct environments:

| Tier | Environment | Underlying Transport | Typical Latency | Key Benefit |
| :--- | :--- | :--- | :---: | :--- |
| **Tier 1: In-Process** | Same application | Direct pointer swap & mutex condition | **~7.6 µs** | Zero-copy, replaces lock orchestration |
| **Tier 2: Local IPC** | Separate OS processes | Unix Domain Sockets (Linux/macOS) & Named Pipes (Win32) | **~21.5 µs** | Built-in framing, no stale replies on timeout |
| **Tier 3: Network** | Different physical machines | UDP Datagrams or TCP streams (LAN / Wi-Fi / WAN) | **Sub-millisecond** | No HTTP/gRPC overhead, runs on Wi-Fi MCUs |
| **Tier 4: Microcontrollers**| Bare-metal embedded | Serial UART, USB CDC, SPI | Platform clock | Zero heap (`malloc`), fits in 126–337 B RAM |

---

## Why Use SRR in Your System? The 4 Real-World Scenarios

1. **You Have a Heterogeneous Stack (Polyglot Software + Hardware):**
   Most real-world systems mix technologies: a UI in Go or Python, a high-speed DSP or crypto daemon in C, and a motor or sensor pod on an embedded microcontroller (Pico, ESP32, Arduino).
   - *Without SRR:* You write gRPC or HTTP between Go and Python, Unix sockets with ad-hoc framing between Go and C, and custom binary packets over UART to the microcontroller. You now maintain **three completely different communication stacks**, three different timeout mechanisms, and three sets of parsing bugs.
   - *With SRR:* Every tier speaks the exact same Send/Receive/Reply contract. Your Go service can issue an RPC directly to an Arduino motor controller using the identical API it uses to talk to a local C daemon.

2. **You Want Synchronous RPC That Cannot Desynchronize (The Stale-Reply Trap):**
   In standard raw sockets (TCP or Unix Domain Sockets), if a client sets a 100 ms timeout and the server takes 105 ms to answer:
   - The client times out and moves on.
   - The server's late reply sits quietly in the socket buffer.
   - When the client sends its *next* request and reads, **it receives the stale reply from the previous transaction**. Your data is now silently corrupted.
   - *With SRR:* Every transaction has an automatic 32-bit transaction ID and an atomic single-winner state machine. If a timeout fires, that transaction is permanently dead. Any late reply is discarded automatically by SRR. Your message stream never desynchronizes.

3. **You Want Thread Safety Without Mutex Deadlocks:**
   If you are passing data between C threads, wrapping shared memory in `pthread_mutex_t` and `pthread_cond_t` leads to race conditions, priority inversion, and deadlocks. With SRR, threads communicate by passing discrete messages into bounded channels (`srr_send` blocks until `srr_reply`), achieving clean message-passing concurrency with **~7.6 µs** median latency.

4. **You Need to Run on Zero-Heap Silicon:**
   You cannot run gRPC, ZeroMQ, or HTTP servers on a bare-metal microcontroller with 2 KB of RAM. SRR's embedded profiles use **zero bytes of dynamic heap allocation (`malloc`)**, fitting in **126–337 bytes of static RAM** on an 8-bit Arduino ATmega328P.

---

## When NOT to Use SRR (Architectural Non-Goals)

Engineering is about trade-offs. SRR is intentionally optimized for **low-latency control-plane RPC, telemetry pulses, and embedded coordination**. It is the wrong tool if:

1. **You Are Streaming High-Bandwidth Bulk Data (Video, Audio PCM, File Transfers):**
   - If you need to stream 4K video, continuous raw audio, or multi-megabyte files, use **raw streaming byte pipes** (raw TCP, Unix stream sockets, or shared memory ring buffers).
   - *Why:* Breaking gigabytes of continuous streaming data into discrete lock-step request-reply frames adds unnecessary framing and acknowledgment overhead. Use streaming sockets for the high-bandwidth **data plane**, and use SRR for the **control plane** (e.g., `START_STREAM`, `STOP_STREAM`, `SET_BITRATE`).

2. **You Need Massive Pub/Sub Fan-Out to Thousands of Subscribers:**
   - If your architecture requires an event bus broadcasting to hundreds or thousands of decoupled dynamic consumers (like topic trees in **MQTT, Apache Kafka, or NATS**), SRR is not a broker.
   - *Why:* SRR is fundamentally a point-to-point Send/Receive/Reply architecture with bounded in-memory queues. It does not provide consumer groups, disk persistence, or dynamic topic filtering.

3. **You Are Building Public Internet APIs (HTTPS, TLS, OAuth2):**
   - If you are exposing public-facing web endpoints to mobile apps or third-party web browsers across the open internet, use **HTTPS / REST, gRPC, or GraphQL**.
   - *Why:* SRR has no built-in TLS handshake, OAuth2/JWT auth middleware, or HTTP/2 stack. It is built for internal system IPC, LAN networks, and hardware links. (Though local browser dashboards can easily interface via the included WebSocket bridge).

4. **You Need Message Durability Across Reboots (Disk-Backed Queues):**
   - If messages must be written to disk, survive server power cycles, and be retried hours later if a worker is offline (like **RabbitMQ, Celery, or AWS SQS**), SRR is not a message queue broker.
   - *Why:* SRR is an in-memory, real-time message-passing system. When queues are full, it returns fast backpressure (`SRR_QUEUE_FULL`) in 40 nanoseconds rather than spooling to disk.

5. **Your Entire Stack is Cloud-Only Microservices in Kubernetes:**
   - If all your services live in the cloud and consist strictly of Go, Java, or Python talking across cloud nodes, **gRPC** is usually a better fit. gRPC provides automated schema codegen, service meshes (Envoy), and distributed tracing out of the box. SRR's design trade-offs (zero-heap embedded profiles, tiny footprint, microsecond local IPC) are unnecessary when you already have gigabytes of cloud RAM.

---

## Message-Oriented: What Can You Send Across It?

**SRR is 100% discrete message-oriented, never stream-oriented.**

You **never** have to write a while-loop to handle partial reads, track byte counts, search for newline `\n` delimiters, or assemble fragmented TCP/serial streams in your application.

* A call to `srr_send(conn, buf, 42, ...)` delivers **exactly one discrete message of 42 bytes** to `srr_receive()`.
* When the server calls `srr_reply(req, reply_buf, 3)`, the client unblocks with **exactly one discrete reply of 3 bytes**.
* Over physical byte streams (serial UART, USB CDC, or TCP), SRR's framing engine automatically packetizes and verifies the frame using **COBS (Consistent Overhead Byte Stuffing)** and a **CRC-16 checksum**.

### What Types of Data Can You Send?

SRR treats payloads as **opaque byte buffers (`const void *`)**, meaning you can send anything:

| Payload Type | Example | When to Use |
| :--- | :--- | :--- |
| **Plain Text / ASCII** | `"SET volume 80"`, `"STATUS"` | Simple command shells, CLI tools, debugging scripts. |
| **Structured Text** | JSON, YAML, or XML strings | Web gateways, browser dashboards, configuration files. |
| **Binary C Structs** | `struct sensor_packet { float x, y, z; uint32_t t; }` | High-performance telemetry, robotics, audio DSP. Zero serialization overhead. |
| **Binary Serialization** | Protocol Buffers, FlatBuffers, CBOR, MessagePack | Schema-driven polyglot architectures. |
| **Native Pulses** | `srr_pulse(conn, code, value)` | **Zero payload overhead:** Sends a 32-bit `code` and 64-bit `value` directly in the header (ideal for ticks, alarms, and GPIO triggers). |

Every request also carries built-in routing metadata in its 32-byte wire header:
* `service_id` (16-bit): Target service (e.g., `10 = MotorController`, `20 = AudioEngine`).
* `operation_id` (16-bit): Action to perform (e.g., `1 = Start`, `2 = SetSpeed`).
* `trans_id` (32-bit): Unique correlation ID managed automatically by SRR.

### The QNX-Style Struct & Union Pattern (Zero-Copy Command Dispatch)

How do real-world embedded and safety-critical systems structure messages over SRR without serializing into JSON or incurring dynamic heap allocations?

Historically, QNX applications and drivers used a **single-buffer `union` dispatch pattern**:
1. **Request Structs** start with a 16-bit `type` (opcode) field.
2. The server defines a `union` of all possible request structs to know the maximum payload size at compile time.
3. The server inspects the leading `msg->type` and switches directly to the corresponding struct pointer:

```c
// 1. Define typed request payloads
typedef struct { uint16_t type; uint16_t motor_id; float speed; } req_set_speed_t;
typedef struct { uint16_t type; uint16_t motor_id; }              req_get_telemetry_t;

// 2. Define server request union
typedef union {
    uint16_t            type;
    req_set_speed_t     set_speed;
    req_get_telemetry_t get_telemetry;
} server_msg_union_t;

// 3. Server zero-copy single-buffer dispatch
const server_msg_union_t *msg = (const server_msg_union_t *)srr_request_data(req);
switch (msg->type) {
case MSG_SET_SPEED:
    set_motor_speed(msg->set_speed.motor_id, msg->set_speed.speed);
    srr_reply(req, &ack, sizeof(ack));
    break;
case MSG_GET_TELEMETRY:
    srr_reply(req, &telemetry, sizeof(telemetry));
    break;
}
```

*(On wire transports using `srr_embedded.h`, the 32-byte wire header's built-in `operation_id` field serves as this discriminator directly!)*

For full working code and typed reply handling, see [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md#3-idiomatic-payload-design-structs-unions--zero-copy-dispatch).

### Zero-Copy Scatter-Gather I/O (`srr_sendv` & `srr_replyv`)

For high-throughput Host IPC and in-process threads, SRR provides **Scatter-Gather Vector I/O** (`srr_sendv()`, `srr_sendv_timed()`, `srr_replyv()`). You can transmit a separate command header struct and a large data payload buffer across the channel in a **single atomic syscall** (`writev` / `sendmsg`) with **zero intermediate staging copies**:

```c
srr_iovec_t send_iov[2] = {
    { .iov_base = &header, .iov_len = sizeof(header) },
    { .iov_base = bulk_data, .iov_len = bulk_data_len }
};
srr_sendv(conn, send_iov, 2, reply_iov, 2, &reply_size);
```
See [examples/example_scatter_gather.c](examples/example_scatter_gather.c) for complete working code.

---

## How to Use It (The Core Mental Model)

SRR provides two foundational interaction primitives:

```mermaid
sequenceDiagram
    autonumber
    actor Client
    participant SRR as SRR Channel / Wire
    actor Server

    Note over Client,Server: Mode 1: Synchronous Request-Reply (Control / RPC)
    Client->>SRR: srr_send(conn, request_data)
    activate Client
    Note over Client: Client blocks safely
    SRR->>Server: srr_receive(chan, &req)
    activate Server
    Note over Server: Server processes request
    Server->>SRR: srr_reply(req, reply_data)
    deactivate Server
    SRR-->>Client: Reply delivered (unblocks client)
    deactivate Client

    Note over Client,Server: Mode 2: Asynchronous Pulse (Telemetry / Ticks / Alarms)
    Client-)SRR: srr_pulse(conn, code, value)
    Note over Client: Fire-and-forget (non-blocking)
    SRR-)Server: Delivered to srr_receive queue
```

### The Adopter's Mental Model: 3 Core Shifts

1. **Think in Transactions, Not Byte Streams:**
   You never write loops to handle partial reads, track byte counts, search for newline `\n` delimiters, or assemble fragmented TCP/serial streams. You submit an entire message and receive an entire reply. If a timeout occurs, that transaction is permanently dead—it will never pollute future reads.

2. **The Two Interaction Primitives (Send vs. Pulse):**
   * **Need an answer or confirmation?** Use `srr_send()` (Client blocks safely until Server answers). Ideal for RPC commands, parameter updates, and queries.
   * **Fire-and-forget event or telemetry?** Use `srr_pulse()` (Client never blocks, Server never replies). Ideal for 100 Hz sensor ticks, heartbeats, alarms, and GPIO triggers.

3. **Code to Services, Not Physical Cables:**
   Avoid hardcoding `/dev/ttyUSB0` or IP addresses in business logic. Connect to a symbolic service name (`"motor_controller"`). Whether that service lives across a thread pointer, a Unix socket, a UDP network datagram, or an Arduino over USB serial, your application code is identical.

---

### The Golden Rule for Servers: "Always Answer or Dispose"

When a server dequeues a request from `srr_receive(chan, &req)`, the client is suspended waiting for a resolution. The server **must** do one of the following:

* **Success:** `srr_reply(req, reply_data, len)` — delivers response data and unblocks client with `SRR_OK`. Automatically disposes of the request handle.
* **Business Error:** `srr_reply_error(req, SRR_INVALID)` — unblocks client with an explicit error code. Automatically disposes of the request handle.
* **Cancellation / Abandonment:** `srr_request_dispose(req)` — drops the request and safely unblocks the client with `SRR_CANCELLED` (no hanging clients).
* **If it's a Pulse (`srr_request_is_pulse(req)`):** Read `srr_pulse_code()` and `srr_pulse_value()`, then call `srr_request_dispose(req)`. (Never call `srr_reply()` on a pulse).

---

## Key Highlights

- **Predictable Control-Plane Transactions:** A client initiates a transaction with `srr_send()` (or `srr_send_timed()`) and blocks until the server answers with `srr_reply()` or a terminal state occurs (timeout, disconnect, channel closure).
- **Single-Winner Resolution:** Concurrent race paths between replies, timeouts, peer disconnections, and channel shutdown are strictly synchronized—a transaction never completes twice.
- **Three-Tier Architecture:** Complete separation between transaction state logic, wire framing/serialization, and platform execution backends.
- **Zero-Heap Embedded Profiles:** Dedicated profiles for microcontrollers (RP2040 Pico, AVR ATmega328P, ESP32, and Parallax Propeller P1) operating entirely on caller-provided static buffers without dynamic heap allocation.
- **Measured Local Performance:** Median round-trip latency of **7.63 µs** in-process, **~340,000 transactions/sec** on 4-thread workloads, and **~2.04 Million frames/sec** COBS framing throughput (`-O3`, Linux x86_64).
- **Leak & Sanitizer Tested:** Verified across the native test suites with Valgrind (`0` leaks), ASan/UBSan, and TSan.

---

## Architectural Boundaries

```text
+-------------------------------------------------------------------------------+
|                               1. SRR Core Layer                               |
|   - Channels, Connections, Requests, Replies, and Pulses                      |
|   - Single-winner transaction state machine & lifetime management             |
|   - Bounded queues and backpressure signaling (SRR_QUEUE_FULL)                |
+-------------------------------------------------------------------------------+
                                        |
       +--------------------------------+-------------------------------+
       |                                                                |
+------------------------------------+  +-----------------------------------------------+
|     2. Execution Backends          |  |         3. Wire & Framing Layer               |
|  - POSIX Threads (pthreads)        |  |  - COBS byte stuffing (0x00 delimiter)        |
|  - POSIX IPC (Unix Domain Sockets) |  |  - CRC-16-CCITT integrity verification        |
|  - Windows IPC (Named Pipes)       |  |  - Explicit Little-Endian field packing       |
|  - Embedded Cooperative Engine     |  |  - Streaming chunk parser (zero heap alloc)   |
|  - AVR Tiny Profile (ATmega328P)   |  +-----------------------------------------------+
|  - ESP32 FreeRTOS Task Adapter     |                          |
|  - Parallax P1 Multi-Cog Hub RAM   |                  Physical Transports
+------------------------------------+          (Serial UART, UDP Datagram, USB CDC)
```

---

## Embedded Profile Matrix

| Profile | Target Platforms | Concurrency Model | Dynamic Heap | Static RAM Footprint | Code Size (.text) | Max Payload |
|---|---|---|:---:|:---:|:---:|:---:|
| **Full** | Linux, macOS, Windows | `pthread` / Win32 | Dynamic (`malloc`) | ~14 KB | ~18 KB | Configurable |
| **Compact** | RP2040 Raspberry Pi Pico | Cooperative main-loop | **Zero** | ~2 KB | ~4.1 KB | 512 B |
| **Tiny** | AVR ATmega328P (Arduino) | Cooperative main-loop | **Zero** | **337 B (default) / 126 B (compact-only)** | **4828 B (default) / 2542 B (compact-only)** | 32 B (16 B trimmed) |
| **RTOS** | ESP32 (ESP-IDF) | FreeRTOS tasks/mutexes | FreeRTOS Init Heap | ~8 KB | ~2.7 KB | Configurable |
| **Multi-Cog**| Parallax Propeller P1 | 8-Cog Hub RAM mailbox | **Zero** | **~1.1 KB** | **~2.5 KB** | 64 B |

---

## Performance Benchmarks (-O3, Linux x86_64)

Empirical measurements gathered from `make bench` (`benchmarks/bench_srr.c`):

| Benchmark Scenario | Payload / Configuration | Throughput | Median (p50) | 95th Percentile | 99th Percentile |
|---|---|:---:|:---:|:---:|:---:|
| **Pthreads In-Process** | 1 Client -> 1 Server (64B) | **119,762 ops/s** | **7.63 µs** | 9.91 µs | 15.38 µs |
| **Pthreads Multi-Threaded** | 4 Clients -> 4 Servers (64B) | **339,627 ops/s** | **9.75 µs** | 20.65 µs | 30.72 µs |
| **Unix Domain Sockets (IPC)**| 1 Client -> 1 Server (64B) | **43,457 ops/s** | **21.48 µs** | 29.55 µs | 45.31 µs |
| **Queue-Full Rejection** | Saturated Queue (Capacity 32) | **12,946,841 ops/s** | **0.05 µs (50 ns)**| 0.08 µs | 0.09 µs |
| **Wire Frame Encoding** | Header (32B) + Payload (64B) + CRC | **2,038,597 frames/s**| **0.44 µs (440 ns)**| 0.45 µs | 0.45 µs |
| **Wire Streaming Parser** | 1-Byte Chunk Incremental Feed | **1,477,835 frames/s**| **0.63 µs (630 ns)**| 0.63 µs | 0.79 µs |
| **Serial Full-Duplex Link** | 32B Payload End-to-End | **7,771 ops/s** | **121.08 µs** | 150.48 µs | 262.12 µs |

---

## Quickstart Examples

### 1. In-Process & Cross-Process IPC (POSIX & Windows)

```c
#include <stdio.h>
#include <string.h>
#include "srr/srr.h"

/* Server */
void run_server(void) {
    srr_channel_t *chan = NULL;
    srr_channel_create_service("echo_service", NULL, &chan);

    srr_request_t *req = NULL;
    while (srr_receive(chan, &req) == SRR_OK) {
        if (srr_request_is_pulse(req)) {
            printf("Received pulse: code=%u val=%lu\n",
                   srr_pulse_code(req), (unsigned long)srr_pulse_value(req));
            srr_request_dispose(req);
            continue;
        }

        const char *data = (const char *)srr_request_data(req);
        char reply[128];
        snprintf(reply, sizeof(reply), "ACK: %s", data);
        srr_reply(req, reply, strlen(reply) + 1);
    }
    srr_channel_destroy(chan);
}

/* Client */
void run_client(void) {
    srr_connection_t *conn = NULL;
    srr_connect("echo_service", NULL, &conn);

    char reply[128];
    size_t reply_len = 0;
    srr_status_t st = srr_send_timed(conn, "HELLO", 6, reply, sizeof(reply), &reply_len, 1000);
    if (st == SRR_OK) {
        printf("Server replied: %s\n", reply);
    }

    /* Fire-and-forget asynchronous notification */
    srr_pulse(conn, 1, 100);

    srr_disconnect(conn);
}
```

### 2. Zero-Heap Microcontroller Endpoint (RP2040 Pico / Bare Metal)

```c
#include "srr_embedded.h"

static int device_info_handler(uint16_t svc, uint16_t op, const uint8_t *req, size_t req_len,
                               uint8_t *reply, size_t cap, size_t *out_len, void *ud) {
    (void)svc; (void)op; (void)req; (void)req_len; (void)ud;
    const char *info = "RP2040-PICO-1.0";
    size_t len = strlen(info);
    if (cap < len) return -1;
    memcpy(reply, info, len);
    *out_len = len;
    return 0;
}

int main(void) {
    /* Statically allocated buffers - zero dynamic memory */
    static uint8_t rx[512], dec[512], tx[512], rep[512];
    srr_endpoint_t ep;

    srr_endpoint_init(&ep, 0x1001, uart_write_bytes, NULL,
                      rx, sizeof(rx), dec, sizeof(dec),
                      tx, sizeof(tx), rep, sizeof(rep));

    srr_endpoint_register_service(&ep, 1, device_info_handler, NULL);

    while (1) {
        int b = uart_read_byte();
        if (b >= 0) {
            srr_endpoint_feed_byte(&ep, (uint8_t)b);
        }
    }
}
```

### 3. Cross-Machine Network RPC (UDP / Wi-Fi / LAN)

Synchronous Request/Reply between two separate physical machines (e.g., laptop controlling a remote robot or Wi-Fi ESP32 pod) without HTTP, TLS, or connection handshakes:

```c
#include "srr_udp.h"

/* Machine B (Server / Robot listening on LAN port 8888) */
void run_network_server(void) {
    srr_udp_endpoint_t *srv = srr_udp_server_create(8888, NULL);
    srr_udp_peer_t *peer = NULL;
    srr_wire_header_t hdr;
    char req[256];
    size_t req_len = 0;

    while (srr_udp_server_receive(srv, &hdr, req, sizeof(req), &req_len, &peer, -1) == 0) {
        /* Process request and reply directly to the remote client */
        const char *reply = "PONG_FROM_MACHINE_B";
        srr_udp_server_reply(srv, peer, hdr.trans_id, hdr.service_id, hdr.operation_id,
                             reply, strlen(reply) + 1, false);
        srr_udp_peer_free(peer);
    }
    srr_udp_close(srv);
}

/* Machine A (Client on Laptop / Controller) */
void run_network_client(void) {
    srr_udp_endpoint_t *cli = srr_udp_client_create("192.168.1.50", 8888, NULL);

    char reply[64];
    size_t reply_len = 0;
    /* Synchronous network request: blocks until Machine B replies or 200ms timeout fires */
    int rc = srr_udp_request(cli, 10 /* service */, 1 /* op */,
                             "PING", 5, reply, sizeof(reply), &reply_len, 200 /* ms timeout */);
    if (rc == 0) {
        printf("Machine B answered: %s\n", reply);
    }

    /* Fire-and-forget one-way network telemetry pulse */
    srr_udp_pulse(cli, 10, 5, "HEARTBEAT", 10);

    srr_udp_close(cli);
}
```

### 4. BEAM Ecosystem (Erlang, Elixir, Gleam)

```erlang
%% Erlang: Synchronous GenServer call & async pulse
{ok, Client} = srr_client:start_link("srr_synth").
{ok, Reply} = srr_client:call(Client, <<"STATUS">>).
ok = srr_client:pulse(Client, 1, 16).
```

```elixir
# Elixir (octetta/srr_wire): Supervised GenServer client
{:ok, reply} = SRR.Client.request(client, 1, 0x01, <<>>)
:ok = SRR.Client.pulse(client, 1, 0x03, <<13, 1>>)
```

```gleam
// Gleam: Type-safe BitArray wire encoding or Erlang FFI
let assert Ok(client) = srr.connect("srr_synth")
let assert Ok(reply) = srr.call(client, <<"STATUS":utf8, 0:8>>)
let _ = srr.pulse(client, 1, 16)
```

---

## Command-Line Tool (`tools/srr_cli`)

SRR includes a developer CLI for querying, benchmarking, and interacting with endpoints:

```bash
# Query device information from simulated Pico endpoint
./tools/srr_cli --sim info

# Ping simulated microcontroller endpoint
./tools/srr_cli --sim ping

# Send synchronous request over IPC to synthesizer server
./tools/srr_cli --ipc srr_synth req 0 0 "SET cutoff 2200.0"

# Send asynchronous pulse over physical serial port
./tools/srr_cli --serial /dev/ttyACM0 --baud 115200 pulse 10 1 ALARM
```

---

## Language Adapters & Multi-Language Ecosystem

In addition to the C library (`libsrr.a`, `libsrr.so`), SRR includes reference language adapters under `adapters/` using standard libraries—requiring **zero third-party dependencies** and zero C compiler toolchains:

| Language | Directory | Key Facilities | Transports | Status |
|---|---|---|---|:---:|
| **Go** | [`adapters/go/`](adapters/go/) | Client & Server, Goroutine pools | IPC (Unix Sockets), UDP, Pulses | Native Standard Library |
| **Python** | [`adapters/python/`](adapters/python/) | Synchronous client, Resolver, Context managers | IPC (Unix Sockets), UDP, Pulses | Native Standard Library |
| **Node.js** | [`adapters/node/`](adapters/node/) | Promise/async API, zero npm dependencies | IPC (Unix Sockets), UDP, Pulses | Native Standard Library |
| **Ruby** | [`adapters/ruby/`](adapters/ruby/) | Pure Ruby client, zero gems | IPC (Unix Sockets), UDP, Pulses | Native Standard Library |
| **Perl** | [`adapters/perl/`](adapters/perl/) | Pure Perl client, zero CPAN | IPC (Unix Sockets), UDP, Pulses | Native Standard Library |
| **PHP** | [`adapters/php/`](adapters/php/) | Pure PHP client, zero PECL | IPC (Unix Sockets), UDP, Pulses | Native Standard Library |
| **Erlang (BEAM)** | [`adapters/beam/`](adapters/beam/) | OTP `gen_server`, Port Driver | IPC, Stdio Packet Bridge | Native OTP |
| **Elixir** | [`octetta/srr_wire`](https://github.com/octetta/srr_wire) | Standalone Hex/Mix package (`SRR.Wire`, `SRR.Client`, Full & Compact) | Serial, UDP, Port, FakeDevice | Native BEAM |
| **Gleam** | [`adapters/gleam/`](adapters/gleam/) | Bitstring wire framing, type-safe RPC | IPC (Unix Sockets), Pulses | Native BEAM |

See the [`examples/go/`](examples/go/) directory for runnable Go client and microservice server implementations.

---

## Building and Verification

```bash
# Build static library libsrr.a, examples, CLI tools, and BEAM port driver
make all

# Run all 15 native unit and integration test suites
make test

# Run native test suites under Valgrind (0 errors, 0 memory leaks check)
make test-valgrind

# Run cross-language protocol conformance suite
make test-conformance

# Run AddressSanitizer and UndefinedBehaviorSanitizer
make test-asan

# Run ThreadSanitizer
make test-tsan

# Run BEAM (Erlang, Gleam) integration tests
make test-beam

# Run full adapter suite (BEAM + WebAudio browser gateway + native adapters)
make test-adapters

# Execute complete verification suite
make test-all

# Run nanosecond microbenchmark suite with -O3
make bench

# Cross-compile Windows library (libsrr_win32.a) and executables via MinGW
make win32
```

---

## Documentation Index

- **[Getting Started Guide](docs/GETTING_STARTED.md):** Tutorial covering threads, local IPC, struct/union dispatch, timeouts, pulses, and language adapters.
- **[Architecture Specification](docs/ARCHITECTURE.md):** Core abstractions, single-winner transaction state machine, transports, and teardown rules.
- **[Wire Protocol & Conformance](docs/WIRE_PROTOCOL.md):** 24-byte IPC header, 32-byte Full & 4-byte Compact wire layouts, COBS, CRC-16-CCITT, and canonical test vectors.
- **[C API Reference](docs/API_REFERENCE.md):** Function reference for Core, Wire, Serial, and Embedded APIs.
- **[Embedded Profiles & Targets](docs/EMBEDDED_AND_TARGETS.md):** AVR Tiny (`126–337 B` RAM), RP2040 Pico, ESP32, Propeller P1 Multi-Cog / Spin SID, and host simulators.
- **[Future-Facing Transport Speculation](docs/FUTURE_TRANSPORTS.md):** Design notes on Bluetooth (SPP/BLE), USB (HID/Bulk/WebUSB), SPI/I²C, CAN-FD, `shm+eventfd`, `rpmsg`, and AtomVM.
- **[Future-Facing Speculation: Live-Coding, Emacs & LFE](docs/FUTURE_LIVECODING_AND_EMACS.md):** RFC for algoravers/live-coders on Emacs + BEAM/LFE (`minimidio`) and self-describing SRR gateways.
- **[BEAM Inter-Op Guide (Erlang / Elixir / Gleam)](adapters/beam/README.md):** Native Unix Domain Socket `gen_server`, port drivers, [`srr_wire`](https://github.com/octetta/srr_wire), and Gleam bitstring framing.
- **[ElixirConf Talk Slides (`srr-beam-avr/slides`)](https://github.com/octetta/srr-beam-avr/tree/main/slides):** Reveal.js deck (`R` for Presenter/Reader notes) covering SRR Wire, 8-bit AVR (`srr-beam-avr`), and Propeller P1 SID (`srr-beam-p1`).

---

## License & Origin

- **SPDX-License-Identifier:** `MIT` — see [`LICENSE`](LICENSE).
- **Clean-room origin:** Inspired by QNX's Send/Receive/Reply (SRR) IPC model, with **zero QNX code present**. Resurrected and extended (including the 4-byte compact wire profile and multi-target transports) by **Joseph Ellis Stewart** (`octetta` on GitHub / LinkedIn).
