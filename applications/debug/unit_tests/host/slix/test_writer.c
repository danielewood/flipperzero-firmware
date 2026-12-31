#include <nfc/protocols/slix/slix_poller_i.h>
#include <nfc/protocols/slix/slix_write_plan.h>
#include <nfc/helpers/iso13239_crc.h>
#include <assert.h>
#include "nfc_v_guard.h"
#include "nfc_v_trace.h"
#include "test_storage.h"

/* Simulated ISO15693-3 transceiver. No device or RF interfaces are present. */
enum Fault {
    Nominal,
    Protected,
    MissingCard,
    ProtectedSource,
    LastUnaddressedTimeout,
    UnaddressedStatusTimeout,
    UnaddressedUnsupported,
    MissingSecurity,
    ShortSecurity,
    ExtraSecurity,
    SecurityBadCrc,
    UnknownSecurity,
    MismatchUid,
    NoMemory,
    Geometry64,
    ExtraSysinfo,
    MissingRead,
    ShortRead,
    BadReadCrc,
    WriteTimeoutLanded,
    WriteTimeoutLost,
    AckMismatch,
    FieldLossAfterWrite,
    FinalPassChanged,
    AckBadCrc,
    AckExtra,
    AckShort,
    AckHalfBit,
    AckUnknownFlag,
    ExplicitError,
    FirstBlockLocked,
    SecondBlockLocked,
    UnchangedLocked,
    SameImage,
    UidOnlyDifference,
    SwapAfterConfirm,
    DifferentAfterConfirm,
    NewLockAfterConfirm,
    ChangedStatusAfterConfirm,
    LegacySource,
    CancelBeforeWriting,
    CancelAfterFirstBlock,
    LossOnSecondBlock,
    NoTagAfterConfirm,
    NoSecurityAfterConfirm,
    Repeated,
    FullImage,
    SingleBlock
};
static const uint8_t uid[8] = {0xE0, 4, 1, 0x10, 0x11, 0x22, 0x33, 0x44};
static const uint8_t wire_12[17] =
    {0x22, 0x21, 0x44, 0x33, 0x22, 0x11, 0x10, 1, 4, 0xE0, 12, 0x12, 0x34, 0x56, 0x78, 0x65, 0xC2};
static const uint8_t desired[112] =
    {[48] = 0x12, [49] = 0x34, [50] = 0x56, [51] = 0x78, [108] = 0xAB, [111] = 0xCD};
struct Nfc {
    enum Fault fault;
    bool confirmed;
    uint8_t uid[8], memory[112], locks[28], err;
    unsigned calls, reads, sys, status, writes, verified, final_reads, last;
    bool pending;
};
static unsigned tests;
static void check_pass(const char* label) {
    printf("ok %u  %s\n", ++tests, label);
}

NfcError nfc_poller_trx(Nfc* t, const BitBuffer* tx, BitBuffer* rx, uint32_t wait) {
    t->calls++;
    assert(iso13239_crc_check(Iso13239CrcTypeDefault, tx));
    const uint8_t* p = bit_buffer_get_data(tx);
    size_t len = bit_buffer_get_size_bytes(tx);
    const int cmd = p[1];
    bool addr = p[0] == 0x22;
    uint8_t wire[8];
    for(int i = 0; i < 8; i++)
        wire[i] = t->uid[7 - i];
    if(addr) {
        assert(len >= 12 && memcmp(p + 2, wire, 8) == 0);
    } else {
        assert(p[0] == (cmd == 1 ? 0x26 : 0x02));
        assert(cmd != 0x21);
    }
    assert(wait == (cmd == 0x21 ? 298320U : 4202U));
    if(t->pending) assert(cmd == 0x20 && addr && p[10] == t->last);
    uint8_t resp[40] = {0};
    size_t size = 1;
    bool corrupt = false, truncate_bits = false;
    enum Fault f = t->fault;
    switch(cmd) {
    case 1:
        assert(len == 5 && p[2] == 0);
        if(f == NoTagAfterConfirm && t->confirmed) return NfcErrorTimeout;
        size = 10;
        memcpy(resp + 2, wire, 8);
        break;
    case 0x2B:
        assert(len == (addr ? 12 : 4));
        resp[1] = 0x0F;
        memcpy(resp + 2, wire, 8);
        resp[12] = 27;
        resp[13] = 3;
        resp[14] = 1;
        size = 15;
        if(addr) {
            t->sys++;
            if(f == MismatchUid) resp[2] ^= 1;
            if(f == NoMemory) {
                resp[1] = 0;
                size = 10;
            }
            if(f == Geometry64) resp[12] = 63;
            if(f == ExtraSysinfo) size++;
        }
        break;
    case 0x20: {
        assert(len == (addr ? 13 : 5));
        uint8_t block = p[addr ? 10 : 2];
        assert(block < 28);
        if(!addr && f == LastUnaddressedTimeout && block == 27) return NfcErrorTimeout;
        if(!addr && f == UnaddressedUnsupported && block == 27) {
            resp[0] = 1;
            resp[1] = 1;
            size = 2;
            break;
        }
        memcpy(resp + 1, t->memory + 4 * block, 4);
        size = 5;
        if(addr) {
            t->reads++;
            if(f == MissingRead && block == 27) return NfcErrorTimeout;
            if(f == ShortRead && block == 27) size--;
            if(f == BadReadCrc && block == 27) corrupt = true;
            if(t->pending) {
                assert(t->last == block);
                t->pending = false;
                if(f == FieldLossAfterWrite || (f == LossOnSecondBlock && t->writes == 2))
                    return NfcErrorTimeout;
                if(f == AckMismatch) resp[1] ^= 1;
                t->verified++;
            } else if(t->writes) {
                assert(t->final_reads++ == block);
                if(f == FinalPassChanged && block == 4) resp[4] ^= 1;
            }
        }
        break;
    }
    case 0x2C: {
        size_t off = addr ? 10 : 2;
        assert(len == off + 4 && p[off] == 0 && p[off + 1] == 27);
        memcpy(resp + 1, t->locks, 28);
        size = 29;
        if(!addr && f == UnaddressedStatusTimeout) return NfcErrorTimeout;
        if(addr) {
            t->status++;
            if(f == MissingSecurity || (f == NoSecurityAfterConfirm && t->confirmed))
                return NfcErrorTimeout;
            if(f == ShortSecurity) size--;
            if(f == ExtraSecurity) size++;
            if(f == UnknownSecurity) resp[4] = 2;
            if(f == SecurityBadCrc) corrupt = true;
        }
        break;
    }
    case 0x21: {
        assert(addr && t->confirmed && t->sys == 2 && t->status == 2 && t->reads >= 56);
        assert(len == 17);
        uint8_t block = p[10];
        assert(block < 28 && !t->locks[block]);
        if(f == FullImage)
            assert(block == t->writes && memcmp(p + 11, desired + 4 * block, 4) == 0);
        else if(!t->writes)
            assert(memcmp(p, wire_12, 17) == 0);
        else
            assert(t->writes == 1 && block == 27 && memcmp(p + 11, desired + 4 * block, 4) == 0);
        t->writes++;
        t->last = block;
        if(f == ExplicitError) {
            resp[0] = 1;
            resp[1] = t->err;
            size = 2;
            break;
        }
        if(f != WriteTimeoutLost) memcpy(t->memory + 4 * block, p + 11, 4);
        t->pending = true;
        if(f == WriteTimeoutLanded || f == WriteTimeoutLost) return NfcErrorTimeout;
        if(f == AckExtra) size = 2;
        if(f == AckShort) resp[0] = 1;
        if(f == AckUnknownFlag) resp[0] = 8;
        if(f == AckBadCrc) corrupt = true;
        if(f == AckHalfBit) truncate_bits = true;
        break;
    }
    default:
        assert(!"Unexpected opcode");
        abort();
    }
    bit_buffer_reset(rx);
    bit_buffer_append_bytes(rx, resp, size);
    iso13239_crc_append(Iso13239CrcTypeDefault, rx);
    if(corrupt) ((uint8_t*)bit_buffer_get_data(rx))[size + 1] ^= 1;
    if(truncate_bits) bit_buffer_set_size(rx, bit_buffer_get_size(rx) - 1);
    return NfcErrorNone;
}
static Iso15693_3Poller make_poller(Nfc* tag) {
    Iso15693_3Poller p = {
        .nfc = tag,
        .tx_buffer = bit_buffer_alloc(64),
        .rx_buffer = bit_buffer_alloc(64),
        .data = iso15693_3_alloc()};
    return p;
}
static void cleanup(Iso15693_3Poller* p) {
    bit_buffer_free(p->tx_buffer);
    bit_buffer_free(p->rx_buffer);
    iso15693_3_free(p->data);
}
static void activation_tests(void) {
    Nfc t = {0};
    memcpy(t.uid, uid, 8);
    Iso15693_3Poller p = make_poller(&t);
    Iso15693_3Data* copy = iso15693_3_alloc();
    const enum Fault modes[] = {
        Nominal, LastUnaddressedTimeout, UnaddressedUnsupported, UnaddressedStatusTimeout};
    const char* names[] = {
        "complete blank activation",
        "timeout on blank block 27",
        "unsupported blank block 27",
        "security timeout on otherwise complete activation"};
    for(size_t i = 0; i < 4; i++) {
        t.fault = modes[i];
        assert(iso15693_3_poller_activate(&p, p.data) == Iso15693_3ErrorNone);
        iso15693_3_copy(copy, p.data);
        assert(
            !memcmp(copy->uid, uid, 8) &&
            !memcmp(simple_array_cget_data(copy->block_data), t.memory, 112));
        assert(
            copy->read_state ==
            ((i == 0 || i == 3) ? Iso15693_3ReadComplete : Iso15693_3ReadIncomplete));
        assert(copy->security_complete == (i == 0));
        SlixData source = {.iso15693_3_data = copy};
        assert(slix_writer_is_supported(&source) == (i == 0 || i == 3));
        check_pass(names[i]);
    }
    iso15693_3_reset(copy);
    assert(copy->read_state == Iso15693_3ReadIncomplete && !copy->security_complete);
    iso15693_3_free(copy);
    unsigned before = t.calls;
    uint8_t data[32] = {0}, error = 55;
    assert(
        iso15693_3_poller_write_block_addressed(&p, p.data, 256, data, 4, &error) ==
            Iso15693_3ErrorFormat &&
        error == 0);
    assert(
        iso15693_3_poller_write_block_addressed(&p, p.data, 28, data, 4, &error) ==
        Iso15693_3ErrorFormat);
    assert(
        iso15693_3_poller_write_block_addressed(&p, p.data, 7, data, 5, &error) ==
        Iso15693_3ErrorFormat);
    assert(
        iso15693_3_poller_read_block_addressed(&p, p.data, 28, data, 4) == Iso15693_3ErrorFormat);
    assert(
        iso15693_3_poller_get_blocks_security_addressed(&p, p.data, data, 0) ==
        Iso15693_3ErrorFormat);
    assert(
        iso15693_3_poller_get_blocks_security_addressed(&p, p.data, data, 29) ==
        Iso15693_3ErrorFormat);
    assert(t.calls == before);
    check_pass("bounds failures before RF");
    cleanup(&p);
}
static SlixWriteStatus run_stage(SlixWriter* writer, Nfc* tag, SlixWriteProgress* progress) {
    Iso15693_3Poller iso = make_poller(tag);
    Iso15693_3Error activation = iso15693_3_poller_activate(&iso, iso.data);
    SlixPoller slix = {.iso15693_3_poller = &iso};
    Iso15693_3PollerEvent event = {.type = Iso15693_3PollerEventTypeReady};
    if(tag->fault == NoTagAfterConfirm && tag->confirmed) {
        assert(activation == Iso15693_3ErrorTimeout);
        event.type = Iso15693_3PollerEventTypeError;
    } else {
        assert(activation == Iso15693_3ErrorNone);
    }
    SlixWriteStatus status;
    int loops = 0;
    for(;;) {
        assert(loops++ < 130);
        unsigned before = tag->calls;
        SlixWriteExchange exchange = {0};
        status = slix_writer_step_ex(writer, &slix, &event, progress, &exchange);
        assert((exchange.command != 0) == (tag->calls != before));
        if(exchange.command == 0x21) {
            assert(exchange.block < 28 && tag->confirmed);
            if(tag->fault == WriteTimeoutLost || tag->fault == WriteTimeoutLanded)
                assert(exchange.result == Iso15693_3ErrorTimeout);
        }
        assert(tag->calls - before <= 1);
        if(tag->fault == CancelAfterFirstBlock && progress->verified == 1) break;
        if(status != SlixWriteScanning && status != SlixWriteWriting &&
           status != SlixWriteVerifying && status != SlixWriteSearching) {
            before = tag->calls;
            assert(
                slix_writer_step(writer, &slix, &event, progress) == status &&
                before == tag->calls);
            break;
        }
    }
    cleanup(&iso);
    return status;
}
static void test_transfer(
    const char* name,
    enum Fault f,
    uint8_t err,
    SlixWriteStatus expected,
    unsigned writes,
    unsigned verified,
    int block) {
    Nfc t = {.fault = f, .err = err};
    memcpy(t.uid, uid, 8);
    if(f == FirstBlockLocked) t.locks[12] = 1;
    if(f == SecondBlockLocked) t.locks[27] = 1;
    if(f == UnchangedLocked) t.locks[2] = 1;
    if(f == SameImage || f == UidOnlyDifference) memcpy(t.memory, desired, sizeof(desired));
    if(f == FullImage) memset(t.memory, 0xFF, 112);
    if(f == SingleBlock) memcpy(t.memory + 108, desired + 108, 4);
    Iso15693_3Data* image = iso15693_3_alloc();
    memcpy(image->uid, uid, 8);
    /* A source UID is never a desired value, even when every user block differs. */
    if(f != SameImage) {
        const uint8_t suffix[] = {0xDE, 0xAD, 0xBE, 0xEF};
        memcpy(image->uid + 4, suffix, sizeof(suffix));
    }
    image->system_info = (Iso15693_3SystemInfo){.flags = 4, .block_count = 28, .block_size = 4};
    image->read_state = f == LegacySource ? Iso15693_3ReadLegacy : Iso15693_3ReadComplete;
    simple_array_init(image->block_data, 112);
    memcpy(simple_array_get_data(image->block_data), desired, 112);
    SlixData src = {.iso15693_3_data = image};
    SlixWriter* w = slix_writer_alloc(&src);
    assert(w);
    SlixWriteProgress p = {0};
    slix_writer_confirm(w); /* premature confirmation must have no effect */
    SlixWriteStatus status = run_stage(w, &t, &p);
    assert(!t.writes);
    assert(p.legacy == (f == LegacySource));
    if(f == UidOnlyDifference) {
        assert(status == SlixWriteIdentical && !p.total && !p.verified);
        assert(!memcmp(p.uid, uid, sizeof(uid)));
        assert(memcmp(image->uid, p.uid, sizeof(uid)) != 0);
        // A stray confirm after a no-op cannot arm another operation.
        slix_writer_confirm(w);
        assert(run_stage(w, &t, &p) == SlixWriteIdentical && !t.writes);
    }
    if(status == SlixWritePreview && f != CancelBeforeWriting) {
        assert(!memcmp(p.uid, uid, 8));
        unsigned changes = f == SingleBlock ? 1 : (f == FullImage ? 28 : 2);
        assert(p.total == changes && p.verified == 0);
        if(f == SwapAfterConfirm) t.uid[7] ^= 1;
        if(f == DifferentAfterConfirm) t.memory[48] = 0x99;
        if(f == NewLockAfterConfirm) t.locks[27] = 1;
        if(f == ChangedStatusAfterConfirm) t.locks[0] = 1;
        Storage sd = {0};
        if(f == Protected) assert(nfc_v_guard_change(&sd, p.uid, true));
        if(f == ProtectedSource) assert(nfc_v_guard_change(&sd, image->uid, true));
        if(f == MissingCard) sd.failed = true;
        NfcVGuard guard = nfc_v_guard_confirm_data(&sd, w, &p);
        assert(
            guard == (f == Protected   ? NfcVGuardProtected :
                      f == MissingCard ? NfcVGuardUnavailable :
                                         NfcVGuardClear));
        t.confirmed = guard == NfcVGuardClear;
        status = run_stage(w, &t, &p);
    }
    if(status != expected || t.writes != writes || p.verified != verified ||
       (block >= 0 && p.block != block)) {
        fprintf(
            stderr,
            "FAILED %s status=%d expected=%d writes=%u verified=%u block=%u\n",
            name,
            status,
            expected,
            t.writes,
            p.verified,
            p.block);
        abort();
    }
    if(f == ExplicitError)
        assert(p.tag_error == err);
    else
        assert(!p.tag_error);
    if(status == SlixWriteSuccess) {
        assert(!memcmp(p.uid, uid, sizeof(uid)));
        assert(!memcmp(t.uid, uid, sizeof(uid)));
        assert(!memcmp(t.memory, desired, 112));
        assert(t.verified == writes && t.final_reads == 28 && t.reads == 56 + writes + 28);
    }
    slix_writer_free(w);
    if(f == Repeated) {
        w = slix_writer_alloc(&src);
        assert(w);
        t.confirmed = false;
        t.writes = 0;
        assert(run_stage(w, &t, &p) == SlixWriteIdentical && !t.writes);
        slix_writer_free(w);
    }
    iso15693_3_free(image);
    check_pass(name);
}
static void storage_tests(void) {
    Storage sd = {0};
    uint8_t alt[8];
    memcpy(alt, uid, 8);
    alt[7] ^= 1;
    assert(nfc_v_guard_check(NULL, uid) == NfcVGuardUnavailable);
    assert(nfc_v_guard_check(&sd, NULL) == NfcVGuardUnavailable);
    sd.missing_folder = true;
    assert(nfc_v_guard_check(&sd, uid) == NfcVGuardUnavailable);
    sd.missing_folder = false;
    assert(nfc_v_guard_change(&sd, uid, true));
    assert(!strcmp(sd.marker, "/ext/nfc/.protect-E004011011223344"));
    assert(nfc_v_guard_check(&sd, alt) == NfcVGuardClear);
    assert(!nfc_v_guard_change(&sd, alt, false));
    assert(!nfc_v_guard_change(&sd, uid, true));
    sd.failed = true;
    assert(!nfc_v_guard_change(&sd, uid, false));
    sd.failed = false;
    assert(nfc_v_guard_check(&sd, uid) == NfcVGuardProtected);
    assert(nfc_v_guard_change(&sd, uid, false));
    assert(nfc_v_guard_check(&sd, uid) == NfcVGuardClear);
    check_pass("guard persists by exact UID and handles failed removal");

    unsigned before = sd.opens;
    NfcVTrace* trace = nfc_v_trace_alloc(false);
    assert(!trace && !nfc_v_trace_start(trace));
    assert(nfc_v_trace_finish(trace, &sd, "data", "cancelled", 0) && sd.opens == before);
    trace = nfc_v_trace_alloc(true);
    nfc_v_trace_detection(trace, 28, 4, "base-SLIX");
    for(unsigned i = 0; i < 160; i++)
        nfc_v_trace_record(trace, nfc_v_trace_start(trace), 0x21, 12, Iso15693_3ErrorTimeout, 0);
    assert(sd.opens == before);
    assert(nfc_v_trace_finish(trace, &sd, "data", "verify-failed", 1));
    assert(strstr(sd.log, "layout=28x4") && strstr(sd.log, "verify-failed verified_blocks=1"));
    assert(
        strstr(sd.log, "cmd=21 arg=0C us=16 response=timeout") && strstr(sd.log, "truncated=1"));
    assert(nfc_v_trace_finish(nfc_v_trace_alloc(true), &sd, "identify", "read-only", 0));
    assert(strstr(sd.log, "op=identify") && strstr(sd.log, "op=data"));
    sd.size = 128 * 1024;
    assert(nfc_v_trace_finish(nfc_v_trace_alloc(true), &sd, "uid", "cancelled", 0));
    assert(strstr(sd.log, "op=uid") && !strstr(sd.log, "op=data"));
    sd.fail_write = true;
    assert(!nfc_v_trace_finish(nfc_v_trace_alloc(true), &sd, "data", "success", 28));
    check_pass("logging opt-in, results, timing, bounded append, rollover and I/O failure");
}

#define RUN(f, s, w, v, b) test_transfer(#f, f, 0, SlixWrite##s, w, v, b)
int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    activation_tests();
    storage_tests();
    RUN(Protected, Preview, 0, 0, -1);
    RUN(MissingCard, Preview, 0, 0, -1);
    RUN(ProtectedSource, Success, 2, 2, 255);
    RUN(Nominal, Success, 2, 2, 255);
    RUN(SingleBlock, Success, 1, 1, 255);
    RUN(FullImage, Success, 28, 28, 255);
    RUN(LegacySource, Success, 2, 2, 255);
    RUN(Repeated, Success, 2, 2, 255);
    RUN(SameImage, Identical, 0, 0, -1);
    RUN(UidOnlyDifference, Identical, 0, 0, -1);
    RUN(FirstBlockLocked, Locked, 0, 0, 12);
    RUN(SecondBlockLocked, Locked, 0, 0, 27);
    RUN(UnchangedLocked, Success, 2, 2, 255);
    RUN(SwapAfterConfirm, WrongTag, 0, 0, -1);
    RUN(DifferentAfterConfirm, Changed, 0, 0, -1);
    RUN(NewLockAfterConfirm, Locked, 0, 0, 27);
    RUN(ChangedStatusAfterConfirm, Changed, 0, 0, -1);
    RUN(MissingSecurity, ReadFailed, 0, 0, -1);
    RUN(NoSecurityAfterConfirm, ReadFailed, 0, 0, -1);
    RUN(NoTagAfterConfirm, ReadFailed, 0, 0, -1);
    RUN(ShortSecurity, ReadFailed, 0, 0, -1);
    RUN(ExtraSecurity, ReadFailed, 0, 0, -1);
    RUN(SecurityBadCrc, ReadFailed, 0, 0, -1);
    RUN(UnknownSecurity, ReadFailed, 0, 0, -1);
    RUN(MismatchUid, WrongTag, 0, 0, -1);
    RUN(NoMemory, ReadFailed, 0, 0, -1);
    RUN(Geometry64, WrongTag, 0, 0, -1);
    RUN(ExtraSysinfo, ReadFailed, 0, 0, -1);
    RUN(MissingRead, ReadFailed, 0, 0, 27);
    RUN(ShortRead, ReadFailed, 0, 0, 27);
    RUN(BadReadCrc, ReadFailed, 0, 0, 27);
    RUN(WriteTimeoutLanded, Success, 2, 2, 255);
    RUN(WriteTimeoutLost, VerifyFailed, 1, 0, 12);
    RUN(AckMismatch, VerifyFailed, 1, 0, 12);
    RUN(FieldLossAfterWrite, VerifyFailed, 1, 0, 12);
    RUN(LossOnSecondBlock, VerifyFailed, 2, 1, 27);
    RUN(FinalPassChanged, VerifyFailed, 2, 2, 4);
    RUN(AckBadCrc, Failed, 1, 0, 12);
    RUN(AckExtra, Failed, 1, 0, 12);
    RUN(AckShort, Failed, 1, 0, 12);
    RUN(AckHalfBit, Failed, 1, 0, 12);
    RUN(AckUnknownFlag, Failed, 1, 0, 12);
    test_transfer("ISO 01 10", ExplicitError, 0x10, SlixWriteFailed, 1, 0, 12);
    test_transfer("ISO 01 12", ExplicitError, 0x12, SlixWriteLocked, 1, 0, 12);
    test_transfer("ISO 01 13", ExplicitError, 0x13, SlixWriteFailed, 1, 0, 12);
    RUN(CancelBeforeWriting, Preview, 0, 0, -1);
    RUN(CancelAfterFirstBlock, Writing, 1, 1, 27);
    printf("%u test groups passed\n", tests);
    return 0;
}
