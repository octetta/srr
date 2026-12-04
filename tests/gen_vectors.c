#include <stdio.h>
#include <stdint.h>
#include "srr_wire.h"

static void print_hex(const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        printf("%02x", buf[i]);
    }
}

static void emit_vec(
    const char *name,
    const char *profile,
    srr_wire_profile_t prof_enum,
    uint16_t msg_type,
    uint16_t flags,
    uint16_t service_id,
    uint16_t op_id,
    uint32_t session_id,
    uint64_t trans_id,
    const uint8_t *payload,
    size_t plen,
    int comma)
{
    srr_wire_header_t hdr = {
        .magic = SRR_WIRE_MAGIC,
        .version = SRR_WIRE_VERSION,
        .msg_type = msg_type,
        .flags = flags,
        .service_id = service_id,
        .operation_id = op_id,
        .reserved = 0,
        .session_id = session_id,
        .trans_id = trans_id,
        .payload_len = (uint32_t)plen
    };
    uint8_t frame[128];
    size_t flen = srr_wire_encode_frame_profile(&hdr, payload, plen, prof_enum, frame, sizeof(frame));

    printf("  {\n");
    printf("    \"name\": \"%s\",\n", name);
    printf("    \"profile\": \"%s\",\n", profile);
    printf("    \"msg_type\": %u,\n", msg_type);
    printf("    \"flags\": %u,\n", flags);
    printf("    \"service_id\": %u,\n", service_id);
    printf("    \"operation_id\": %u,\n", op_id);
    printf("    \"session_id\": %u,\n", session_id);
    printf("    \"trans_id\": %llu,\n", (unsigned long long)trans_id);
    printf("    \"payload_hex\": \""); print_hex(payload, plen); printf("\",\n");
    printf("    \"wire_bytes\": %zu,\n", flen);
    printf("    \"wire_hex\": \""); print_hex(frame, flen); printf("\"\n");
    printf("  }%s\n", comma ? "," : "");
}

int main(void) {
    uint8_t gpio_pl[2] = { 13, 1 };
    uint8_t pong_pl[4] = { 'P', 'O', 'N', 'G' };

    printf("[\n");
    emit_vec("gpio_write_full",    "full",    SRR_WIRE_PROFILE_FULL,    SRR_WIRE_REQUEST, 0, 1, 3, 1, 1,   gpio_pl, 2, 1);
    emit_vec("gpio_write_compact", "compact", SRR_WIRE_PROFILE_COMPACT, SRR_WIRE_REQUEST, 0, 1, 3, 0, 1,   gpio_pl, 2, 1);
    emit_vec("ping_reply_full",    "full",    SRR_WIRE_PROFILE_FULL,    SRR_WIRE_REPLY,   0, 1, 1, 1, 42,  pong_pl, 4, 1);
    emit_vec("ping_reply_compact", "compact", SRR_WIRE_PROFILE_COMPACT, SRR_WIRE_REPLY,   0, 1, 1, 0, 42,  pong_pl, 4, 1);
    emit_vec("pulse_gpio_full",    "full",    SRR_WIRE_PROFILE_FULL,    SRR_WIRE_PULSE,   0, 1, 3, 1, 0,   gpio_pl, 2, 1);
    emit_vec("pulse_gpio_compact", "compact", SRR_WIRE_PROFILE_COMPACT, SRR_WIRE_PULSE,   0, 1, 3, 0, 0,   gpio_pl, 2, 1);
    emit_vec("error_7_full",       "full",    SRR_WIRE_PROFILE_FULL,    SRR_WIRE_ERROR,   7, 1, 5, 1, 256, NULL,    0, 1);
    emit_vec("error_7_compact",    "compact", SRR_WIRE_PROFILE_COMPACT, SRR_WIRE_ERROR,   7, 1, 5, 0, 0,   NULL,    0, 0);
    printf("]\n");
    return 0;
}
