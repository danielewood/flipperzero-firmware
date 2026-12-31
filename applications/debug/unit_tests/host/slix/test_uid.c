#include "nfc_v_uid.h"
#include "test_storage.h"
#include <nfc/protocols/iso15693_3/iso15693_3_poller_i.h>
#include <nfc/helpers/iso13239_crc.h>
#include <assert.h>

// Independent synthetic ISO 15693 tag below the real poller. All UID bytes in
// this model are in air order, unlike the app's display-order inputs.
static const uint8_t requested[8] = {0xE0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
static const uint8_t air[8] = {0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0xE0};
static const uint8_t alternate[8] = {0xE0, 0x00, 0xDE, 0xAD, 0xBE, 0xEF, 0xCA, 0xFE};
static const uint8_t alternate_air[8] = {0xFE, 0xCA, 0xEF, 0xBE, 0xAD, 0xDE, 0x00, 0xE0};
static const uint8_t marker[] = {0xA5, 0x2B, 0x44, 0x2C, 0x21, 0xAE, 0x93, 0};
typedef enum {
    Normal,
    Alternate,
    NoStatus,
    Locked,
    Same,
    WrongSelection,
    Protected,
    NoStorage,
    Cancel,
    Swapped,
    ChangedData,
    ChangedLock,
    LostBefore,
    Second,
    MaskIgnored,
    GuardReadable,
    GuardTimeout,
    ChangedLast,
    Interrupted,
    NoAck,
    ErrorAck,
    BadCrc,
    ExtraAck,
    NoRetention,
    LostAfter,
    DataAfter,
    LockAfter,
    AfiAfter,
    NoMarker,
    BadMirror,
    ConflictingMarker,
    InfoMismatch,
    InfoChanged,
    InfoAfter,
    Unsupported,
} Scenario;

struct Nfc {
    NfcVUidJob* job;
    NfcVUidHint gen;
    Scenario scenario;
    uint8_t blocks, uid[8], data[320], locks[80], afi;
    unsigned writes, masks, guard, fail_at;
    bool approved;
};

static unsigned count;
static bool matches(const uint8_t* uid, const uint8_t* mask, size_t bits) {
    for(size_t i = 0; i < bits; i++) {
        if((uid[i / 8] ^ mask[i / 8]) & (1U << (i % 8))) return false;
    }
    return true;
}

static void program(Nfc* t, const uint8_t* p, size_t len) {
    // Check the PM3 example and a second user-selected UID with a leading zero.
    static const uint8_t one[][7] = {
        {2, 0x21, 0x3E, 0, 0, 0, 0},
        {2, 0x21, 0x3F, 0x69, 0x96, 0, 0},
        {2, 0x21, 0x38, 0x77, 0x66, 0x55, 0x44},
        {2, 0x21, 0x39, 0x33, 0x22, 0x11, 0xE0}};
    static const uint8_t two[][8] = {
        {2, 0xE0, 9, 0x47, 0x3F, 3, 0x8B, 0},
        {2, 0xE0, 9, 0x52, 0, 0, 0, 0},
        {2, 0xE0, 9, 0x40, 0x77, 0x66, 0x55, 0x44},
        {2, 0xE0, 9, 0x41, 0x33, 0x22, 0x11, 0xE0}};
    static const uint8_t three[][7] = {
        {2, 0x21, 0x10, 0x77, 0x66, 0x55, 0x44}, {2, 0x21, 0x11, 0x33, 0x22, 0x11, 0xE0}};
    assert(t->approved && t->masks == 57);
    const uint8_t* expected;
    if(t->gen == NfcVUidGen1) {
        assert(t->guard == 4 && t->writes < 4 && len == 7);
        expected = one[t->writes];
    } else if(t->gen == NfcVUidGen2) {
        assert(t->writes < 4 && len == 8);
        expected = two[t->writes];
    } else {
        assert(t->gen == NfcVUidGen3 && t->writes < 2 && len == 7);
        expected = three[t->writes];
    }
    if(t->scenario == Alternate && (t->gen == NfcVUidGen3 || t->writes >= 2)) {
        assert(!memcmp(expected, p, len - 4));
        assert(!memcmp(alternate_air + (t->writes % 2) * 4, p + len - 4, 4));
    } else {
        assert(!memcmp(expected, p, len));
    }
    if(t->gen == NfcVUidGen3) {
        memcpy(t->data + 4 * p[2], p + 3, 4);
    }
    t->writes++;
    if(t->writes == (t->gen == NfcVUidGen3 ? 2U : 4U) && t->scenario != NoRetention)
        memcpy(t->uid, t->scenario == Alternate ? alternate_air : air, 8);
}

NfcError nfc_poller_trx(Nfc* t, const BitBuffer* tx, BitBuffer* rx, uint32_t wait) {
    assert(iso13239_crc_check(Iso13239CrcTypeDefault, tx));
    const uint8_t* p = bit_buffer_get_data(tx);
    size_t len = bit_buffer_get_size_bytes(tx) - 2;
    uint8_t resp[40] = {};
    size_t n = 1;
    bool corrupt = false;
    assert(wait == ((p[1] == 0x21 || p[1] == 0xE0) ? 298320U : 4202U));
    switch(p[1]) {
    case 1:
        assert(p[0] == 0x26 && p[2] <= 56 && len == 3U + (p[2] + 7U) / 8);
        if(p[2]) {
            assert(t->approved);
            t->masks++;
            if(!matches(t->uid, p + 3, p[2]) && t->scenario != MaskIgnored) {
                if(t->scenario != Second) return NfcErrorTimeout;
                uint8_t second[8];
                memcpy(second, t->uid, 8);
                second[t->fail_at / 8] ^= 1U << (t->fail_at % 8);
                if(!matches(second, p + 3, p[2])) return NfcErrorTimeout;
                memcpy(resp + 2, second, 8);
                n = 10;
                break;
            }
        }
        memcpy(resp + 2, t->uid, 8);
        if(t->scenario == ChangedLast && !p[2] && t->masks) resp[5] ^= 1;
        n = 10;
        break;
    case 0x2B:
        assert(
            (p[0] == 2 && len == 2) || (p[0] == 0x22 && len == 10 && !memcmp(p + 2, t->uid, 8)));
        resp[1] = 0x0F;
        memcpy(resp + 2, t->uid, 8);
        if(p[0] == 0x22 &&
           (t->scenario == InfoMismatch || (t->scenario == InfoChanged && t->approved) ||
            (t->scenario == InfoAfter && t->writes)))
            resp[6] ^= 1;
        resp[11] = t->afi;
        resp[12] = t->blocks - 1;
        resp[13] = 3;
        resp[14] = 1;
        n = 15;
        break;
    case 0x20:
        assert(p[0] == 2 && len == 3);
        if(p[2] >= t->blocks) {
            assert(t->approved && t->gen == NfcVUidGen1);
            t->guard++;
            if(t->scenario == GuardTimeout) return NfcErrorTimeout;
            resp[0] = 1;
            resp[1] = 0x10;
            n = 2;
            if(t->scenario == GuardReadable) {
                resp[0] = resp[1] = 0;
                n = 5;
            }
        } else {
            memcpy(resp + 1, t->data + 4 * p[2], 4);
            n = 5;
        }
        break;
    case 0x2C:
        assert(p[0] == 2 && len == 4 && p[3] < 32 && p[2] + p[3] < t->blocks);
        if(t->scenario == NoStatus && p[2] >= 32) return NfcErrorTimeout;
        n = p[3] + 2;
        memcpy(resp + 1, t->locks + p[2], n - 1);
        break;
    case 0x21:
    case 0xE0:
        program(t, p, len);
        if(t->writes == t->fail_at) {
            if(t->scenario == NoAck) return NfcErrorTimeout;
            if(t->scenario == ErrorAck) {
                resp[0] = 1;
                resp[1] = 3;
                n = 2;
            }
            if(t->scenario == BadCrc) corrupt = true;
            if(t->scenario == ExtraAck) n = 2;
            if(t->scenario == Interrupted) nfc_v_uid_cancel(t->job);
        }
        break;
    default:
        abort();
    }
    bit_buffer_reset(rx);
    bit_buffer_append_bytes(rx, resp, n);
    iso13239_crc_append(Iso13239CrcTypeDefault, rx);
    if(corrupt) ((uint8_t*)bit_buffer_get_data(rx))[n] ^= 1;
    return NfcErrorNone;
}

static NfcVUidStatus activate(Nfc* t) {
    Iso15693_3Poller poller = {
        .nfc = t,
        .tx_buffer = bit_buffer_alloc(64),
        .rx_buffer = bit_buffer_alloc(64),
        .data = iso15693_3_alloc()};
    assert(iso15693_3_poller_activate(&poller, poller.data) == Iso15693_3ErrorNone);
    NfcVUidStatus result = nfc_v_uid_process(t->job, &poller, poller.data);
    iso15693_3_free(poller.data);
    bit_buffer_free(poller.tx_buffer);
    bit_buffer_free(poller.rx_buffer);
    return result;
}

static void exercise(
    NfcVUidHint gen,
    uint8_t blocks,
    Scenario scenario,
    unsigned fail_at,
    NfcVUidStatus expected,
    unsigned writes) {
    Storage sd = {0};
    Nfc t = {
        .gen = gen,
        .scenario = scenario,
        .blocks = blocks,
        .fail_at = fail_at,
        .uid = {0xCC, 0xBB, 0xAA, 0x99, 0x10, 1, 4, 0xE0},
        .afi = 0xA7};
    t.data[blocks * 4 - 1] = 0xAE;
    if(gen == NfcVUidGen3) {
        memcpy(t.data + 0x14 * 4, marker, sizeof(marker));
        memcpy(t.data + 0x10 * 4, t.uid, 8);
        if(scenario == NoMarker) t.data[0x15 * 4 + 3] ^= 1;
        if(scenario == BadMirror) t.data[0x11 * 4] ^= 1;
    }
    if(scenario == ConflictingMarker) memcpy(t.data + 0x14 * 4, marker, sizeof(marker));
    if(scenario == Locked) t.locks[blocks - 1] = 1;
    if(scenario == Same) memcpy(t.uid, air, 8);
    uint8_t input[8];
    const uint8_t* desired = scenario == Alternate ? alternate : requested;
    memcpy(input, desired, 8);
    t.job = nfc_v_uid_alloc(input, 8);
    NfcVTrace* trace = nfc_v_trace_alloc(true);
    nfc_v_uid_set_trace(t.job, trace);
    memset(input, 0, 8);
    assert(t.job && !memcmp(nfc_v_uid_requested(t.job), desired, 8));
    assert(!nfc_v_uid_confirm(t.job, gen, &sd));
    NfcVUidStatus result = activate(&t);
    assert(!t.writes && !t.masks && !t.guard);
    if(result == NfcVUidReview) {
        assert(nfc_v_uid_hint(nfc_v_uid_before(t.job)) == gen);
        if(scenario == Cancel) nfc_v_uid_cancel(t.job);
        if(scenario == Protected || scenario == NoStorage) {
            const uint8_t* target = nfc_v_uid_before(t.job)->uid;
            assert(nfc_v_guard_check(&sd, target) == NfcVGuardClear);
            if(scenario == Protected) {
                assert(nfc_v_guard_change(&sd, target, true));
                assert(nfc_v_guard_check(&sd, desired) == NfcVGuardClear);
            } else
                sd.failed = true;
            assert(!nfc_v_uid_confirm(t.job, gen, &sd));
            sd.failed = false;
            result = activate(&t);
            assert(!t.writes && !t.masks && !t.guard);
        } else if(scenario == WrongSelection) {
            assert(!nfc_v_uid_confirm(t.job, NfcVUidGen1, &sd));
            result = nfc_v_uid_status(t.job);
        } else if(scenario == Cancel) {
            assert(!nfc_v_uid_confirm(t.job, gen, &sd));
            result = activate(&t);
        } else {
            assert(nfc_v_uid_confirm(t.job, gen, &sd));
            assert(!nfc_v_uid_confirm(t.job, gen, &sd));
            t.approved = true;
            if(scenario == Swapped) t.uid[0] ^= 1;
            if(scenario == ChangedData) t.data[blocks * 4 - 1] ^= 1;
            if(scenario == ChangedLock) t.locks[blocks - 1] = 1;
            result = scenario == LostBefore ? nfc_v_uid_process(t.job, NULL, NULL) : activate(&t);
            if(result == NfcVUidVerify) {
                t.approved = false;
                if(scenario == DataAfter) t.data[blocks * 4 - 1] ^= 1;
                if(scenario == LockAfter) t.locks[blocks - 1] = 1;
                if(scenario == AfiAfter) t.afi ^= 1;
                result = scenario == LostAfter ? nfc_v_uid_process(t.job, NULL, NULL) :
                                                 activate(&t);
            }
        }
    }
    if(result != expected || t.writes != writes) {
        fprintf(
            stderr,
            "gen %d scenario %d stage %u result %d expected %d writes %u expected %u\n",
            gen,
            scenario,
            fail_at,
            result,
            expected,
            t.writes,
            writes);
        abort();
    }
    assert(!nfc_v_uid_confirm(t.job, gen, &sd));
    nfc_v_uid_process(t.job, NULL, NULL);
    assert(t.writes == writes);
    assert(sd.opens == (scenario == Protected ? 1U : 0U));
    assert(nfc_v_trace_finish(trace, &sd, "uid", "test", 0));
    assert(strstr(sd.log, "op=uid") && !strstr(sd.log, "E01122") && !strstr(sd.log, "77665544"));
    if(scenario == Protected || scenario == NoStorage)
        assert(!strstr(sd.log, "cmd=21") && !strstr(sd.log, "cmd=E0"));
    if(scenario == ErrorAck) assert(strstr(sd.log, "tag_err=03"));
    if(scenario == NoAck) assert(strstr(sd.log, "cmd=E0") && strstr(sd.log, "response=timeout"));
    if(scenario == Normal)
        assert(strstr(sd.log, "cmd=2B arg=FF us=16") && strstr(sd.log, "truncated=0"));
    nfc_v_uid_free(t.job);
    count++;
}

#define CASE(g, b, s, r, w) exercise(NfcVUidGen##g, b, s, 0, NfcVUid##r, w)
int main(void) {
    assert(!nfc_v_uid_alloc(NULL, 8) && !nfc_v_uid_alloc(requested, 7));
    assert(!nfc_v_uid_alloc((uint8_t[8]){1}, 8));
    assert(nfc_v_uid_hint(NULL) == NfcVUidUnknown);
    CASE(1, 28, Protected, Protected, 0);
    CASE(2, 64, Protected, Protected, 0);
    CASE(3, 80, Protected, Protected, 0);
    CASE(2, 64, NoStorage, GuardError, 0);
    CASE(1, 28, Normal, Success, 4);
    CASE(1, 40, Normal, Success, 4);
    CASE(1, 56, Normal, Success, 4);
    CASE(2, 64, Normal, Success, 4);
    CASE(3, 80, Normal, Success, 2);
    CASE(1, 28, Alternate, Success, 4);
    CASE(2, 64, Alternate, Success, 4);
    CASE(3, 80, Alternate, Success, 2);
    CASE(1, 28, GuardReadable, Unsafe, 0);
    CASE(1, 28, GuardTimeout, Unsafe, 0);
    CASE(3, 80, NoMarker, Unsupported, 0);
    CASE(3, 80, BadMirror, Unsupported, 0);
    CASE(2, 64, ConflictingMarker, Unsupported, 0);
    CASE(2, 64, InfoMismatch, Unsafe, 0);
    CASE(2, 64, InfoChanged, Unsafe, 0);
    CASE(2, 64, InfoAfter, Uncertain, 4);
    CASE(2, 63, Unsupported, Unsupported, 0);
    CASE(2, 64, NoStatus, Incomplete, 0);
    CASE(2, 64, Locked, Locked, 0);
    CASE(2, 64, Same, Identical, 0);
    CASE(2, 64, WrongSelection, Unsafe, 0);
    CASE(2, 64, Cancel, Cancelled, 0);
    CASE(2, 64, Swapped, Changed, 0);
    CASE(2, 64, ChangedData, Changed, 0);
    CASE(2, 64, ChangedLock, Changed, 0);
    CASE(2, 64, LostBefore, Changed, 0);
    for(unsigned bit = 0; bit < 56; bit++)
        exercise(NfcVUidGen2, 64, Second, bit, NfcVUidUnsafe, 0);
    CASE(2, 64, MaskIgnored, Unsafe, 0);
    CASE(2, 64, ChangedLast, Unsafe, 0);
    CASE(2, 64, NoRetention, Mismatch, 4);
    CASE(2, 64, LostAfter, Uncertain, 4);
    CASE(2, 64, DataAfter, Mismatch, 4);
    CASE(2, 64, LockAfter, Mismatch, 4);
    CASE(2, 64, AfiAfter, Mismatch, 4);
    for(unsigned i = 1; i <= 4; i++) {
        exercise(NfcVUidGen2, 64, NoAck, i, NfcVUidUncertain, i);
        exercise(NfcVUidGen1, 28, ErrorAck, i, NfcVUidUncertain, i);
        exercise(NfcVUidGen2, 64, Interrupted, i, NfcVUidUncertain, i);
        exercise(NfcVUidGen2, 64, BadCrc, i, NfcVUidUncertain, i);
        exercise(NfcVUidGen2, 64, ExtraAck, i, NfcVUidUncertain, i);
    }
    printf("%u UID operation groups passed\n", count);
    return 0;
}
