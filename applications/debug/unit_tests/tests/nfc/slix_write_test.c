#include "slix_write_test.h"

#include <furi.h>
#include <nfc/nfc_listener.h>
#include <nfc/protocols/iso15693_3/iso15693_3_i.h>
#include <nfc/protocols/slix/slix_poller.h>
#include <nfc/protocols/slix/slix_write_plan.h>

#include "../test.h" // IWYU pragma: keep

static const uint8_t test_uid[] = {0xE0, 0x04, 0x01, 0x10, 0x11, 0x22, 0x33, 0x44};

MU_TEST(slix_write_plan_test) {
    uint8_t desired[SLIX_PLAN_BYTES] = {};
    uint8_t current[SLIX_PLAN_BYTES] = {};
    uint8_t locks[SLIX_PLAN_BLOCKS] = {};
    SlixPlanImage source = {
        .base_slix = true,
        .blocks = SLIX_PLAN_BLOCKS,
        .width = SLIX_PLAN_WIDTH,
        .length = SLIX_PLAN_BYTES,
        .origin = SlixReadLiveComplete,
        .data = desired,
    };
    memcpy(source.uid, test_uid, sizeof(test_uid));
    SlixPlanImage target = source;
    target.data = current;
    target.uid[7]++;
    SlixWritePlan plan, fresh;
    mu_assert_int_eq(SlixPlanIdentical, slix_plan_build(&plan, &source, &target, locks, 28));
    desired[0] = 0x11;
    desired[111] = 0x22;
    locks[27] = 1;
    mu_assert_int_eq(SlixPlanLocked, slix_plan_build(&plan, &source, &target, locks, 28));
    mu_assert_int_eq(1U << 27, plan.conflicts);
    locks[27] = 0;
    mu_assert_int_eq(SlixPlanUnknownLocks, slix_plan_build(&plan, &source, &target, locks, 27));
    mu_assert_int_eq(SlixPlanReady, slix_plan_build(&plan, &source, &target, locks, 28));
    mu_assert_int_eq(1U | (1U << 27), plan.changed);
    mu_assert_int_eq(SlixPlanReady, slix_plan_build(&fresh, &source, &target, locks, 28));
    mu_assert(slix_plan_matches(&plan, &fresh), "Identical revalidation failed");
    current[0] = 0x33;
    mu_assert_int_eq(SlixPlanReady, slix_plan_build(&fresh, &source, &target, locks, 28));
    mu_assert(!slix_plan_matches(&plan, &fresh), "Same mask hid a changed destination");
    target.blocks = 64;
    mu_assert_int_eq(SlixPlanBadTarget, slix_plan_build(&fresh, &source, &target, locks, 28));
}

MU_TEST(slix_write_response_test) {
    static const struct {
        uint8_t body[3];
        uint8_t length;
        Iso15693_3Error error;
        uint8_t code;
    } cases[] = {
        {{0}, 0, Iso15693_3ErrorUnexpectedResponse, 0},
        {{0}, 1, Iso15693_3ErrorNone, 0},
        {{0, 0}, 2, Iso15693_3ErrorUnexpectedResponse, 0},
        {{8}, 1, Iso15693_3ErrorUnexpectedResponse, 0},
        {{1}, 1, Iso15693_3ErrorUnexpectedResponse, 0},
        {{1, 0}, 2, Iso15693_3ErrorUnexpectedResponse, 0},
        {{1, 0x10}, 2, Iso15693_3ErrorInternal, 0x10},
        {{1, 0x12}, 2, Iso15693_3ErrorInternal, 0x12},
        {{1, 0x13}, 2, Iso15693_3ErrorInternal, 0x13},
        {{1, 0x12, 0}, 3, Iso15693_3ErrorUnexpectedResponse, 0},
    };
    for(size_t i = 0; i < COUNT_OF(cases); ++i) {
        BitBuffer* buf = bit_buffer_alloc(8);
        if(cases[i].length) bit_buffer_copy_bytes(buf, cases[i].body, cases[i].length);
        uint8_t code = 0xFF;
        Iso15693_3Error error = iso15693_3_write_block_response_parse(&code, buf);
        bit_buffer_free(buf);
        mu_assert_int_eq(cases[i].error, error);
        mu_assert_int_eq(cases[i].code, code);
    }
}

static SlixData* slix_write_blank(void) {
    SlixData* data = slix_alloc();
    slix_reset(data);
    slix_set_uid(data, test_uid, sizeof(test_uid));
    Iso15693_3Data* iso = data->iso15693_3_data;
    iso->system_info.flags = ISO15693_3_SYSINFO_FLAG_MEMORY | ISO15693_3_SYSINFO_FLAG_IC_REF |
                             ISO15693_3_SYSINFO_FLAG_AFI | ISO15693_3_SYSINFO_FLAG_DSFID;
    iso->system_info.block_count = SLIX_PLAN_BLOCKS;
    iso->system_info.block_size = SLIX_PLAN_WIDTH;
    iso->system_info.ic_ref = 1;
    simple_array_init(iso->block_data, SLIX_PLAN_BYTES);
    simple_array_init(iso->block_security, SLIX_PLAN_BLOCKS);
    memset(simple_array_get_data(iso->block_data), 0, SLIX_PLAN_BYTES);
    memset(simple_array_get_data(iso->block_security), 0, SLIX_PLAN_BLOCKS);
    iso->read_state = Iso15693_3ReadComplete;
    iso->security_complete = true;
    return data;
}

static bool slix_write_round_trip(Iso15693_3Data* iso) {
    FlipperFormat* ff = flipper_format_string_alloc();
    bool ok = iso15693_3_save(iso, ff) && flipper_format_rewind(ff) && iso15693_3_load(iso, ff, 4);
    flipper_format_free(ff);
    return ok;
}

static bool slix_write_load_legacy(Iso15693_3Data* iso, size_t length) {
    uint8_t bytes[SLIX_PLAN_BYTES + 1] = {};
    uint8_t security[SLIX_PLAN_BLOCKS + 1] = {3, [SLIX_PLAN_BLOCKS] = 1};
    uint32_t count = SLIX_PLAN_BLOCKS;
    uint8_t width = SLIX_PLAN_WIDTH;
    FlipperFormat* ff = flipper_format_string_alloc();
    bool ok = flipper_format_write_uint32(ff, "Block Count", &count, 1) &&
              flipper_format_write_hex(ff, "Block Size", &width, 1) &&
              flipper_format_write_hex(ff, "Data Content", bytes, length) &&
              flipper_format_write_hex(ff, "Security Status", security, sizeof(security)) &&
              flipper_format_rewind(ff) && iso15693_3_load(iso, ff, 4);
    flipper_format_free(ff);
    return ok;
}

MU_TEST(slix_write_source_test) {
    SlixData* data = slix_write_blank();
    Iso15693_3Data* iso = data->iso15693_3_data;
    mu_assert(slix_write_round_trip(iso), "Save and reload failed");
    mu_assert(
        slix_writer_is_supported(data) && iso->security_complete, "Complete zero image lost");
    iso->read_state = Iso15693_3ReadIncomplete;
    iso->security_complete = false;
    mu_assert(slix_write_round_trip(iso), "Incomplete save and reload failed");
    mu_assert(
        !slix_writer_is_supported(data) && !iso->security_complete, "Incomplete read accepted");
    mu_assert(!slix_write_load_legacy(iso, 111), "Short file accepted");
    mu_assert(!slix_write_load_legacy(iso, 113), "Long file accepted");
    mu_assert(slix_write_load_legacy(iso, 112), "Legacy load failed");
    mu_assert(iso->settings.lock_bits.dsfid && iso->settings.lock_bits.afi, "Legacy locks lost");
    const uint8_t* locks = simple_array_cget_data(iso->block_security);
    mu_assert_int_eq(1, locks[27]);
    mu_assert(slix_write_round_trip(iso), "Legacy save and reload failed");
    mu_assert_int_eq(Iso15693_3ReadLegacy, iso->read_state);
    mu_assert(!iso->security_complete, "Saved locks treated as live");
    slix_reset(data);
    mu_assert(!slix_writer_is_supported(data), "Reset retained old source");
    slix_free(data);
}

typedef struct {
    FuriThreadId thread;
    SlixWriter* writer;
    SlixWriteStatus status;
    SlixWriteProgress progress;
} SlixWriteTest;

static NfcCommand slix_write_test_callback(NfcGenericEventEx event, void* context) {
    SlixWriteTest* test = context;
    test->status =
        slix_writer_step(test->writer, event.poller, event.parent_event_data, &test->progress);
    switch(test->status) {
    case SlixWriteSearching:
    case SlixWriteScanning:
    case SlixWriteWriting:
    case SlixWriteVerifying:
        return NfcCommandContinue;
    default:
        furi_thread_flags_set(test->thread, 1U);
        return NfcCommandStop;
    }
}

// FW_CFG_unit_tests links nfc_mock.c. Each phase gets a fresh listener and reader,
// just as confirmation in the app starts a new activation.
static SlixWriteStatus slix_write_test_run(SlixWriteTest* test, SlixData* destination) {
    Nfc* tag = nfc_alloc();
    Nfc* reader = nfc_alloc();
    NfcListener* listener = nfc_listener_alloc(tag, NfcProtocolSlix, destination);
    NfcPoller* poller = nfc_poller_alloc(reader, NfcProtocolSlix);
    test->thread = furi_thread_get_current_id();
    furi_thread_flags_clear(1U);
    nfc_listener_start(listener, NULL, NULL);
    nfc_poller_start_ex(poller, slix_write_test_callback, test);
    uint32_t flag = furi_thread_flags_wait(1U, FuriFlagWaitAny, 10000);
    nfc_poller_stop(poller);
    nfc_poller_free(poller);
    nfc_listener_stop(listener);
    slix_copy(destination, nfc_listener_get_data(listener, NfcProtocolSlix));
    nfc_listener_free(listener);
    nfc_free(reader);
    nfc_free(tag);
    return flag == 1U ? test->status : SlixWriteSearching;
}

MU_TEST(slix_write_transfer_test) {
    SlixData* source = slix_write_blank();
    SlixData* target = slix_write_blank();
    Iso15693_3Data* iso = target->iso15693_3_data;
    iso->uid[7]++;
    iso->system_info.afi = 0x42;
    uint8_t* desired = simple_array_get_data(source->iso15693_3_data->block_data);
    desired[0] = 0xA1;
    desired[49] = 0xB2;
    desired[111] = 0xC3;
    SlixWriteTest test = {.writer = slix_writer_alloc(source)};
    mu_assert_not_null(test.writer);
    slix_writer_confirm(test.writer); // Early confirmation must have no effect.
    mu_assert_int_eq(SlixWritePreview, slix_write_test_run(&test, target));
    mu_assert_int_eq(3, test.progress.total);
    uint8_t blank[SLIX_PLAN_BYTES] = {};
    mu_assert_mem_eq(blank, simple_array_cget_data(iso->block_data), SLIX_PLAN_BYTES);
    mu_assert_mem_eq(iso->uid, test.progress.uid, sizeof(test_uid));
    slix_writer_confirm(test.writer);
    mu_assert_int_eq(SlixWriteSuccess, slix_write_test_run(&test, target));
    mu_assert_int_eq(3, test.progress.verified);
    mu_assert_mem_eq(desired, simple_array_cget_data(iso->block_data), SLIX_PLAN_BYTES);
    mu_assert_int_eq(0x42, iso->system_info.afi);
    mu_assert_int_eq(test_uid[7] + 1, iso->uid[7]);
    slix_writer_free(test.writer);
    test.writer = slix_writer_alloc(source);
    mu_assert_int_eq(SlixWriteIdentical, slix_write_test_run(&test, target));
    mu_assert_int_eq(0, test.progress.verified);
    slix_writer_free(test.writer);
    slix_free(target);
    slix_free(source);
}

MU_TEST(slix_write_rejection_test) {
    SlixData* source = slix_write_blank();
    SlixData* target = slix_write_blank();
    Iso15693_3Data* iso = target->iso15693_3_data;
    uint8_t* desired = simple_array_get_data(source->iso15693_3_data->block_data);
    desired[0] = 0xA1;
    desired[111] = 0xC3;
    uint8_t blank[SLIX_PLAN_BYTES] = {};
    uint8_t* locks = simple_array_get_data(iso->block_security);
    locks[27] = 1;
    SlixWriteTest test = {.writer = slix_writer_alloc(source)};
    mu_assert_not_null(test.writer);
    mu_assert_int_eq(SlixWriteLocked, slix_write_test_run(&test, target));
    mu_assert_int_eq(27, test.progress.block);
    mu_assert_mem_eq(blank, simple_array_cget_data(iso->block_data), SLIX_PLAN_BYTES);
    slix_writer_free(test.writer);

    locks = simple_array_get_data(iso->block_security);
    locks[27] = 0;
    source->iso15693_3_data->read_state = Iso15693_3ReadLegacy;
    test.writer = slix_writer_alloc(source);
    mu_assert_int_eq(SlixWritePreview, slix_write_test_run(&test, target));
    mu_assert(test.progress.legacy, "No legacy warning");
    slix_writer_confirm(test.writer);
    iso->uid[7]++;
    mu_assert_int_eq(SlixWriteWrongTag, slix_write_test_run(&test, target));
    mu_assert_mem_eq(blank, simple_array_cget_data(iso->block_data), SLIX_PLAN_BYTES);
    slix_writer_free(test.writer);

    test.writer = slix_writer_alloc(source);
    mu_assert_int_eq(SlixWritePreview, slix_write_test_run(&test, target));
    slix_writer_confirm(test.writer);
    uint8_t* bytes = simple_array_get_data(iso->block_data);
    bytes[0] = 0xDD;
    mu_assert_int_eq(SlixWriteChanged, slix_write_test_run(&test, target));
    blank[0] = 0xDD;
    mu_assert_mem_eq(blank, simple_array_cget_data(iso->block_data), SLIX_PLAN_BYTES);
    slix_writer_free(test.writer);
    slix_free(target);
    slix_free(source);
}

void run_slix_write_tests(void) {
    MU_RUN_TEST(slix_write_plan_test);
    MU_RUN_TEST(slix_write_response_test);
    MU_RUN_TEST(slix_write_source_test);
    MU_RUN_TEST(slix_write_transfer_test);
    MU_RUN_TEST(slix_write_rejection_test);
}
