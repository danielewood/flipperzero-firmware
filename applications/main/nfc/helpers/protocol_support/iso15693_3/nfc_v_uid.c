#include "nfc_v_uid.h"
#include <stdatomic.h>
#include <string.h>

// PM3 RRG 86468b9f, doc/magic_cards_notes.md (ISO15693), armsrc/iso15693.c.
// Provisional programming wait, in carrier cycles. Measure on isolated test tags.
#define UID_WRITE_WAIT_FC  298320U
#define UID_WIDTH          4U
#define GEN3_UID_OFFSET    (0x10U * UID_WIDTH)
#define GEN3_MARKER_OFFSET (0x14U * UID_WIDTH)

struct NfcVUidJob {
    NfcVTrace* trace;
    Iso15693_3Data* before;
    uint8_t requested[ISO15693_3_UID_SIZE];
    NfcVUidStatus state;
    atomic_bool cancelled;
    BitBuffer* tx;
    BitBuffer* rx;
    bool attempted;
    bool acknowledged;
};

void nfc_v_uid_set_trace(NfcVUidJob* job, NfcVTrace* trace) {
    job->trace = trace;
}

const char* nfc_v_uid_evidence(NfcVUidHint hint) {
    switch(hint) {
    case NfcVUidGen1:
        return "Gen1 size only (low)";
    case NfcVUidGen2:
        return "Gen2 size only (low)";
    case NfcVUidGen3:
        return "Gen3 marker (high)";
    default:
        return "Unknown / unsupported";
    }
}

static bool nfc_v_uid_has_data(const Iso15693_3Data* tag) {
    return tag && tag->uid[0] == 0xE0 &&
           (tag->system_info.flags & ISO15693_3_SYSINFO_FLAG_MEMORY) &&
           tag->system_info.block_size == UID_WIDTH && tag->read_state == Iso15693_3ReadComplete &&
           tag->block_data &&
           simple_array_get_count(tag->block_data) == tag->system_info.block_count * UID_WIDTH;
}

static void nfc_v_uid_reverse(uint8_t wire[8], const uint8_t* uid) {
    for(size_t i = 0; i < ISO15693_3_UID_SIZE; i++)
        wire[i] = uid[7 - i];
}

NfcVUidHint nfc_v_uid_hint(const Iso15693_3Data* tag) {
    if(!nfc_v_uid_has_data(tag)) return NfcVUidUnknown;
    static const uint8_t marker[] = {0xA5, 0x2B, 0x44, 0x2C, 0x21, 0xAE, 0x93, 0x00};
    if(simple_array_get_count(tag->block_data) >= GEN3_MARKER_OFFSET + sizeof(marker)) {
        const uint8_t* data = simple_array_cget_data(tag->block_data);
        if(!memcmp(data + GEN3_MARKER_OFFSET, marker, sizeof(marker))) {
            // Contradictory evidence must never pick a different programming family.
            uint8_t wire[8];
            nfc_v_uid_reverse(wire, tag->uid);
            if(tag->system_info.block_count != 80 ||
               memcmp(data + GEN3_UID_OFFSET, wire, sizeof(wire)))
                return NfcVUidUnknown;
            return NfcVUidGen3;
        }
    }
    switch(tag->system_info.block_count) {
    case 28:
    case 40:
    case 56:
        return NfcVUidGen1;
    case 64:
        return NfcVUidGen2;
    }
    return NfcVUidUnknown;
}

NfcVUidJob* nfc_v_uid_alloc(const uint8_t* requested, size_t length) {
    if(!requested || length != ISO15693_3_UID_SIZE || requested[0] != 0xE0) return NULL;
    NfcVUidJob* job = calloc(1, sizeof(NfcVUidJob));
    job->before = iso15693_3_alloc();
    job->tx = bit_buffer_alloc(16);
    job->rx = bit_buffer_alloc(64);
    memcpy(job->requested, requested, length);
    job->state = NfcVUidScan;
    atomic_init(&job->cancelled, false);
    return job;
}

void nfc_v_uid_free(NfcVUidJob* job) {
    if(!job) return;
    iso15693_3_free(job->before);
    bit_buffer_free(job->tx);
    bit_buffer_free(job->rx);
    free(job);
}

const Iso15693_3Data* nfc_v_uid_before(const NfcVUidJob* job) {
    return job->before;
}

const uint8_t* nfc_v_uid_requested(const NfcVUidJob* job) {
    return job->requested;
}

NfcVUidStatus nfc_v_uid_status(const NfcVUidJob* job) {
    return job->state;
}

bool nfc_v_uid_confirm(NfcVUidJob* job, NfcVUidHint generation, Storage* storage) {
    if(job->state != NfcVUidReview || atomic_load(&job->cancelled)) return false;
    if(generation == NfcVUidUnknown || generation != nfc_v_uid_hint(job->before)) {
        job->state = NfcVUidUnsafe;
        return false;
    }
    NfcVGuard guard = nfc_v_guard_check(storage, job->before->uid);
    if(guard != NfcVGuardClear) {
        job->state = guard == NfcVGuardProtected ? NfcVUidProtected : NfcVUidGuardError;
        return false;
    }
    job->state = NfcVUidArmed;
    return true;
}

void nfc_v_uid_cancel(NfcVUidJob* job) {
    atomic_store(&job->cancelled, true);
}

static bool nfc_v_uid_complete(const Iso15693_3Data* tag) {
    return nfc_v_uid_has_data(tag) && tag->security_complete && tag->block_security &&
           simple_array_get_count(tag->block_security) == tag->system_info.block_count;
}

static NfcVUidStatus nfc_v_uid_preview(NfcVUidJob* job, const Iso15693_3Data* live) {
    if(!nfc_v_uid_complete(live)) return NfcVUidIncomplete;
    if(!memcmp(live->uid, job->requested, sizeof(job->requested))) return NfcVUidIdentical;
    NfcVUidHint generation = nfc_v_uid_hint(live);
    if(generation == NfcVUidUnknown) return NfcVUidUnsupported;

    const uint8_t* locks = simple_array_cget_data(live->block_security);
    for(size_t i = 0; i < live->system_info.block_count; i++) {
        if(locks[i]) return NfcVUidLocked;
    }
    iso15693_3_copy(job->before, live);
    return NfcVUidReview;
}

static Iso15693_3Error nfc_v_uid_exchange(
    NfcVUidJob* job,
    Iso15693_3Poller* poller,
    const uint8_t* bytes,
    size_t length,
    uint32_t wait) {
    bit_buffer_copy_bytes(job->tx, bytes, length);
    bit_buffer_reset(job->rx);
    uint32_t start = nfc_v_trace_start(job->trace);
    Iso15693_3Error error = iso15693_3_poller_send_frame(poller, job->tx, job->rx, wait);
    if(job->trace) {
        uint8_t cmd = bytes[1];
        // Only log known non-UID argument positions.
        uint8_t arg = UINT8_MAX;
        if(cmd == 0xE0)
            arg = bytes[3];
        else if(
            cmd == ISO15693_3_CMD_INVENTORY || cmd == ISO15693_3_CMD_WRITE_BLOCK ||
            cmd == ISO15693_3_CMD_READ_BLOCK)
            arg = bytes[2];
        uint8_t code = 0;
        Iso15693_3Error response = error;
        if(error == Iso15693_3ErrorNone) {
            size_t size = bit_buffer_get_size_bytes(job->rx);
            if(size == 2 && bit_buffer_get_byte(job->rx, 0) == ISO15693_3_RESP_FLAG_ERROR) {
                code = bit_buffer_get_byte(job->rx, 1);
                response = Iso15693_3ErrorCustom;
            } else if(
                !size || bit_buffer_get_byte(job->rx, 0) ||
                (wait == UID_WRITE_WAIT_FC && size != 1)) {
                response = Iso15693_3ErrorUnexpectedResponse;
            }
        }
        nfc_v_trace_record(job->trace, start, cmd, arg, response, code);
    }
    return error;
}

// Activation accepts optional commands and does not bind the system-info
// response UID to inventory. Require a matching addressed response for this job.
static bool
    nfc_v_uid_check_info(NfcVUidJob* job, Iso15693_3Poller* poller, const Iso15693_3Data* live) {
    const Iso15693_3SystemInfo* info = &live->system_info;
    if(!poller || (info->flags & 0xF0)) return false;
    uint8_t request[10] = {0x22, ISO15693_3_CMD_GET_SYS_INFO};
    nfc_v_uid_reverse(request + 2, live->uid);
    uint8_t expected[15] = {0, info->flags};
    memcpy(expected + 2, request + 2, 8);
    size_t length = 10;
    if(info->flags & ISO15693_3_SYSINFO_FLAG_DSFID) expected[length++] = info->dsfid;
    if(info->flags & ISO15693_3_SYSINFO_FLAG_AFI) expected[length++] = info->afi;
    expected[length++] = info->block_count - 1;
    expected[length++] = info->block_size - 1;
    if(info->flags & ISO15693_3_SYSINFO_FLAG_IC_REF) expected[length++] = info->ic_ref;
    return nfc_v_uid_exchange(job, poller, request, sizeof(request), ISO15693_3_FDT_POLL_FC) ==
               Iso15693_3ErrorNone &&
           bit_buffer_get_size_bytes(job->rx) == length &&
           memcmp(expected, bit_buffer_get_data(job->rx), length) == 0;
}

// The programming frames are unaddressed. Probe the disjoint inventory masks for
// every other E0 UID before sending any. This cannot distinguish identical UIDs
// or silent tags, so a physically isolated target is still required.
static bool nfc_v_uid_isolated(NfcVUidJob* job, Iso15693_3Poller* poller) {
    uint8_t wire[8];
    nfc_v_uid_reverse(wire, job->before->uid);
    uint8_t request[10] = {0x26, ISO15693_3_CMD_INVENTORY, 56};
    memcpy(request + 3, wire, 7);
    if(nfc_v_uid_exchange(job, poller, request, sizeof(request), ISO15693_3_FDT_POLL_FC) !=
           Iso15693_3ErrorNone ||
       bit_buffer_get_size_bytes(job->rx) != 10 || bit_buffer_get_byte(job->rx, 0) ||
       memcmp(bit_buffer_get_data(job->rx) + 2, wire, sizeof(wire)))
        return false;
    for(uint8_t i = 0; i < 56; i++) {
        if(atomic_load(&job->cancelled)) return false;
        size_t offset = 3 + i / 8;
        uint8_t bit = 1U << (i % 8);
        request[2] = i + 1;
        request[offset] = (wire[i / 8] & (bit - 1U)) | ((wire[i / 8] ^ bit) & bit);
        if(nfc_v_uid_exchange(job, poller, request, offset + 1, ISO15693_3_FDT_POLL_FC) !=
           Iso15693_3ErrorTimeout)
            return false;
        request[offset] = wire[i / 8];
    }
    return true;
}

// Gen1 registers must be outside the advertised memory AND explicitly unreadable.
// A timeout, readable blank block, or malformed reply is not evidence of safety.
static bool nfc_v_uid_gen1_guard(NfcVUidJob* job, Iso15693_3Poller* poller) {
    static const uint8_t regs[] = {0x38, 0x39, 0x3E, 0x3F};
    uint8_t request[] = {0x02, ISO15693_3_CMD_READ_BLOCK, 0};
    for(size_t i = 0; i < COUNT_OF(regs); i++) {
        request[2] = regs[i];
        if(atomic_load(&job->cancelled) || regs[i] < job->before->system_info.block_count ||
           nfc_v_uid_exchange(job, poller, request, sizeof(request), ISO15693_3_FDT_POLL_FC) !=
               Iso15693_3ErrorNone ||
           bit_buffer_get_size_bytes(job->rx) != 2 ||
           bit_buffer_get_byte(job->rx, 0) != ISO15693_3_RESP_FLAG_ERROR ||
           bit_buffer_get_byte(job->rx, 1) != ISO15693_3_RESP_ERROR_BLOCK_UNAVAILABLE)
            return false;
    }
    return true;
}

static bool
    nfc_v_uid_send(NfcVUidJob* job, Iso15693_3Poller* poller, const uint8_t* frame, size_t length) {
    if(atomic_load(&job->cancelled)) return false;
    job->attempted = true;
    return nfc_v_uid_exchange(job, poller, frame, length, UID_WRITE_WAIT_FC) ==
               Iso15693_3ErrorNone &&
           bit_buffer_get_size_bytes(job->rx) == 1 && bit_buffer_get_byte(job->rx, 0) == 0;
}

static bool nfc_v_uid_program(NfcVUidJob* job, Iso15693_3Poller* poller, NfcVUidHint generation) {
    uint8_t wire[8];
    nfc_v_uid_reverse(wire, job->requested);
    if(generation == NfcVUidGen2) {
        const uint8_t setup[][8] = {
            {0x02, 0xE0, 0x09, 0x47, 0x3F, 0x03, 0x8B, 0x00},
            {0x02, 0xE0, 0x09, 0x52, 0, 0, 0, 0}};
        for(size_t i = 0; i < COUNT_OF(setup); i++) {
            if(!nfc_v_uid_send(job, poller, setup[i], sizeof(setup[i]))) return false;
        }
        uint8_t part[8] = {0x02, 0xE0, 0x09, 0x40};
        for(size_t i = 0; i < 2; i++) {
            part[3] = 0x40 + i;
            memcpy(part + 4, wire + i * 4, 4);
            if(!nfc_v_uid_send(job, poller, part, sizeof(part))) return false;
        }
        return true;
    }

    if(generation == NfcVUidGen1) {
        const uint8_t setup[][7] = {
            {0x02, 0x21, 0x3E, 0, 0, 0, 0}, {0x02, 0x21, 0x3F, 0x69, 0x96, 0, 0}};
        for(size_t i = 0; i < COUNT_OF(setup); i++) {
            if(!nfc_v_uid_send(job, poller, setup[i], sizeof(setup[i]))) return false;
        }
    } else if(generation != NfcVUidGen3) {
        return false;
    }

    // No finalization, lock, rollback or probing by writing.
    uint8_t part[7] = {0x02, ISO15693_3_CMD_WRITE_BLOCK};
    for(size_t i = 0; i < 2; i++) {
        part[2] = (generation == NfcVUidGen1 ? 0x38 : 0x10) + i;
        memcpy(part + 3, wire + i * 4, 4);
        if(!nfc_v_uid_send(job, poller, part, sizeof(part))) return false;
    }
    return true;
}

static NfcVUidStatus nfc_v_uid_verify(NfcVUidJob* job, const Iso15693_3Data* live) {
    if(!nfc_v_uid_complete(live)) return NfcVUidUncertain;
    // Only the UID and, for V3, its two configuration registers may differ.
    Iso15693_3Data* expected = iso15693_3_alloc();
    iso15693_3_copy(expected, job->before);
    memcpy(expected->uid, job->requested, sizeof(job->requested));
    if(nfc_v_uid_hint(job->before) == NfcVUidGen3) {
        uint8_t* data = simple_array_get_data(expected->block_data);
        nfc_v_uid_reverse(data + GEN3_UID_OFFSET, job->requested);
    }
    bool matches = iso15693_3_is_equal(expected, live);
    iso15693_3_free(expected);
    if(!job->acknowledged || atomic_load(&job->cancelled)) return NfcVUidUncertain;
    return matches ? NfcVUidSuccess : NfcVUidMismatch;
}

static bool nfc_v_uid_last_inventory(NfcVUidJob* job, Iso15693_3Poller* poller) {
    uint8_t current[8];
    uint32_t start = nfc_v_trace_start(job->trace);
    Iso15693_3Error error = iso15693_3_poller_inventory(poller, current);
    if(error == Iso15693_3ErrorNone && memcmp(current, job->before->uid, ISO15693_3_UID_SIZE))
        error = Iso15693_3ErrorUidMismatch;
    nfc_v_trace_record(job->trace, start, ISO15693_3_CMD_INVENTORY, 0, error, 0);
    return error == Iso15693_3ErrorNone;
}

NfcVUidStatus
    nfc_v_uid_process(NfcVUidJob* job, Iso15693_3Poller* poller, const Iso15693_3Data* live) {
    if(job->state == NfcVUidVerify) {
        job->state = nfc_v_uid_verify(job, live);
        if(job->state == NfcVUidSuccess && !nfc_v_uid_check_info(job, poller, live))
            job->state = NfcVUidUncertain;
    } else if(atomic_load(&job->cancelled)) {
        job->state = NfcVUidCancelled;
    } else if(job->state == NfcVUidScan) {
        job->state = nfc_v_uid_preview(job, live);
        if(job->state == NfcVUidReview && !nfc_v_uid_check_info(job, poller, live))
            job->state = NfcVUidUnsafe;
    } else if(job->state == NfcVUidArmed) {
        // Consume consent before any RF. A failed preflight must never remain armed.
        job->state = NfcVUidChanged;
        if(!poller || !nfc_v_uid_complete(live) || !iso15693_3_is_equal(job->before, live))
            return job->state;
        NfcVUidHint generation = nfc_v_uid_hint(job->before);
        if(!nfc_v_uid_isolated(job, poller) ||
           (generation == NfcVUidGen1 && !nfc_v_uid_gen1_guard(job, poller)) ||
           !nfc_v_uid_check_info(job, poller, live) || !nfc_v_uid_last_inventory(job, poller)) {
            job->state = atomic_load(&job->cancelled) ? NfcVUidCancelled : NfcVUidUnsafe;
        } else {
            job->acknowledged = nfc_v_uid_program(job, poller, generation);
            job->state = job->attempted ? NfcVUidVerify : NfcVUidCancelled;
        }
    }
    return job->state;
}
