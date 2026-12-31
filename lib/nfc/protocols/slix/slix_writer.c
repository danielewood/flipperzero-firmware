#include "slix_poller_i.h"
#include "slix_write_plan.h"

#include <furi.h>
#include <string.h>

struct SlixWriter {
    SlixWriteStatus state;
    SlixWriteProgress progress;
    SlixWriteExchange exchange;
    SlixPlanImage source;
    uint8_t source_bytes[SLIX_PLAN_BYTES];
    SlixWritePlan preview;
    bool confirmed;

    // Only the addressed identity and geometry survive the activation callback.
    Iso15693_3Data target;
    uint8_t current[SLIX_PLAN_BYTES];
    bool readback_pending;
};

static bool slix_writer_has_geometry(const Iso15693_3SystemInfo* info) {
    return (info->flags & ISO15693_3_SYSINFO_FLAG_MEMORY) &&
           info->block_count == SLIX_PLAN_BLOCKS && info->block_size == SLIX_PLAN_WIDTH;
}

bool slix_writer_is_supported(const SlixData* source) {
    if(!source || !source->iso15693_3_data) return false;

    const Iso15693_3Data* data = slix_get_base_data(source);
    return data->uid[0] == 0xE0 && slix_get_type(source) == SlixTypeSlix &&
           slix_writer_has_geometry(&data->system_info) &&
           (data->read_state == Iso15693_3ReadComplete ||
            data->read_state == Iso15693_3ReadLegacy) &&
           data->block_data && simple_array_get_count(data->block_data) == SLIX_PLAN_BYTES;
}

SlixWriter* slix_writer_alloc(const SlixData* source) {
    if(!slix_writer_is_supported(source)) return NULL;

    const Iso15693_3Data* data = slix_get_base_data(source);
    SlixWriter* writer = calloc(1, sizeof(SlixWriter));
    writer->state = SlixWriteSearching;
    writer->progress.block = UINT8_MAX;
    writer->progress.legacy = data->read_state == Iso15693_3ReadLegacy;
    memcpy(writer->source_bytes, simple_array_cget_data(data->block_data), SLIX_PLAN_BYTES);
    memcpy(writer->source.uid, data->uid, ISO15693_3_UID_SIZE);
    writer->source.base_slix = true;
    writer->source.blocks = SLIX_PLAN_BLOCKS;
    writer->source.width = SLIX_PLAN_WIDTH;
    writer->source.data = writer->source_bytes;
    writer->source.length = SLIX_PLAN_BYTES;
    // Preview is provisional. Even a complete source cannot be written until explicitly confirmed.
    writer->source.origin = writer->progress.legacy ? SlixReadLegacyConfirmed :
                                                      SlixReadSavedComplete;
    return writer;
}

void slix_writer_free(SlixWriter* writer) {
    free(writer);
}

void slix_writer_confirm(SlixWriter* writer) {
    furi_check(writer);
    if(writer->state != SlixWritePreview) return;

    writer->confirmed = true;
    writer->state = SlixWriteSearching;
}

static SlixWriteStatus slix_writer_identify(SlixWriter* writer, Iso15693_3Poller* poller) {
    // Only trust the inventory UID from normal activation. Acquire the entire image
    // and its permissions again using addressed requests to this exact UID.
    const Iso15693_3Data* detected = iso15693_3_poller_get_data(poller);
    if(writer->confirmed && memcmp(writer->preview.uid, detected->uid, ISO15693_3_UID_SIZE) != 0) {
        return SlixWriteWrongTag;
    }

    memcpy(writer->target.uid, detected->uid, ISO15693_3_UID_SIZE);
    memcpy(writer->progress.uid, detected->uid, ISO15693_3_UID_SIZE);
    const SlixData candidate = {.iso15693_3_data = &writer->target};
    if(detected->uid[0] != 0xE0 || slix_get_type(&candidate) != SlixTypeSlix) {
        return SlixWriteWrongTag;
    }

    Iso15693_3SystemInfo info = {};
    Iso15693_3Error error =
        iso15693_3_poller_get_system_info_addressed(poller, &writer->target, &info);
    writer->exchange = (SlixWriteExchange){ISO15693_3_CMD_GET_SYS_INFO, UINT8_MAX, error};
    if(error == Iso15693_3ErrorUidMismatch) return SlixWriteWrongTag;
    if(error != Iso15693_3ErrorNone) return SlixWriteReadFailed;
    if(!slix_writer_has_geometry(&info)) return SlixWriteWrongTag;

    writer->target.system_info = info;
    writer->progress.block = 0;
    return SlixWriteScanning;
}

static uint8_t slix_writer_next_block(uint32_t mask, uint8_t start) {
    for(uint8_t i = start; i < SLIX_PLAN_BLOCKS; ++i) {
        if(mask & (1UL << i)) return i;
    }
    return UINT8_MAX;
}

static SlixWriteStatus slix_writer_scan(SlixWriter* writer, Iso15693_3Poller* poller) {
    SlixWriteProgress* progress = &writer->progress;
    if(progress->block < SLIX_PLAN_BLOCKS) {
        uint8_t* bytes = &writer->current[progress->block * SLIX_PLAN_WIDTH];
        Iso15693_3Error error = iso15693_3_poller_read_block_addressed(
            poller, &writer->target, progress->block, bytes, SLIX_PLAN_WIDTH);
        writer->exchange = (SlixWriteExchange){ISO15693_3_CMD_READ_BLOCK, progress->block, error};
        if(error != Iso15693_3ErrorNone) return SlixWriteReadFailed;
        if(++progress->block == SLIX_PLAN_BLOCKS) progress->block = UINT8_MAX;
        return SlixWriteScanning;
    }

    uint8_t locks[SLIX_PLAN_BLOCKS];
    Iso15693_3Error error = iso15693_3_poller_get_blocks_security_addressed(
        poller, &writer->target, locks, sizeof(locks));
    writer->exchange = (SlixWriteExchange){ISO15693_3_CMD_GET_BLOCKS_SECURITY, 0, error};
    if(error != Iso15693_3ErrorNone) return SlixWriteReadFailed;

    SlixPlanImage target = {
        .base_slix = true,
        .blocks = SLIX_PLAN_BLOCKS,
        .width = SLIX_PLAN_WIDTH,
        .data = writer->current,
        .length = sizeof(writer->current),
        .origin = SlixReadLiveComplete,
    };
    memcpy(target.uid, writer->target.uid, sizeof(target.uid));
    SlixWritePlan fresh;
    SlixPlanResult result =
        slix_plan_build(&fresh, &writer->source, &target, locks, sizeof(locks));
    if(result == SlixPlanLocked) {
        progress->block = slix_writer_next_block(fresh.conflicts, 0);
        return SlixWriteLocked;
    }
    if(result != SlixPlanReady && result != SlixPlanIdentical) return SlixWriteReadFailed;

    if(!writer->confirmed) {
        if(result == SlixPlanIdentical) return SlixWriteIdentical;
        writer->preview = fresh;
        progress->total = __builtin_popcount(fresh.changed);
        return SlixWritePreview;
    }

    // A tag swap, a new lock, or different bytes behind the same mask invalidate consent.
    if(!slix_plan_matches(&writer->preview, &fresh)) return SlixWriteChanged;
    progress->block = slix_writer_next_block(fresh.changed, 0);
    return SlixWriteWriting;
}

static SlixWriteStatus slix_writer_write(SlixWriter* writer, Iso15693_3Poller* poller) {
    SlixWriteProgress* progress = &writer->progress;
    if(!writer->confirmed || progress->block >= SLIX_PLAN_BLOCKS ||
       !(writer->preview.changed & (1UL << progress->block))) {
        return SlixWriteFailed;
    }
    const Iso15693_3Data* detected = iso15693_3_poller_get_data(poller);
    if(memcmp(writer->preview.uid, detected->uid, ISO15693_3_UID_SIZE) != 0) {
        return SlixWriteWrongTag;
    }

    const uint8_t* desired = &writer->preview.desired[progress->block * SLIX_PLAN_WIDTH];
    Iso15693_3Error error = iso15693_3_poller_write_block_addressed(
        poller, &writer->target, progress->block, desired, SLIX_PLAN_WIDTH, &progress->tag_error);
    writer->exchange = (SlixWriteExchange){ISO15693_3_CMD_WRITE_BLOCK, progress->block, error};
    if(progress->tag_error == ISO15693_3_RESP_ERROR_BLOCK_LOCKED) return SlixWriteLocked;
    if(error != Iso15693_3ErrorNone && error != Iso15693_3ErrorTimeout) return SlixWriteFailed;

    // The tag can finish programming without a detectable ACK. Never retransmit here.
    writer->readback_pending = true;
    return SlixWriteWriting;
}

static SlixWriteStatus slix_writer_verify(SlixWriter* writer, Iso15693_3Poller* poller) {
    SlixWriteProgress* progress = &writer->progress;
    const uint8_t* desired = &writer->preview.desired[progress->block * SLIX_PLAN_WIDTH];
    uint8_t bytes[SLIX_PLAN_WIDTH];
    Iso15693_3Error error = iso15693_3_poller_read_block_addressed(
        poller, &writer->target, progress->block, bytes, sizeof(bytes));
    writer->exchange = (SlixWriteExchange){ISO15693_3_CMD_READ_BLOCK, progress->block, error};
    if(error != Iso15693_3ErrorNone || memcmp(bytes, desired, sizeof(bytes)) != 0) {
        return SlixWriteVerifyFailed;
    }

    if(writer->readback_pending) {
        writer->readback_pending = false;
        progress->verified++;
        progress->block = slix_writer_next_block(writer->preview.changed, progress->block + 1);
        if(progress->block != UINT8_MAX) return SlixWriteWriting;

        // Start an independent verification pass that includes unchanged blocks.
        progress->block = 0;
        return SlixWriteVerifying;
    }

    if(++progress->block < SLIX_PLAN_BLOCKS) return SlixWriteVerifying;
    progress->block = UINT8_MAX;
    return SlixWriteSuccess;
}

static SlixWriteStatus slix_writer_advance(
    SlixWriter* writer,
    Iso15693_3Poller* poller,
    const Iso15693_3PollerEvent* event) {
    if(writer->state == SlixWriteSearching) {
        if(event->type != Iso15693_3PollerEventTypeReady) {
            // Wait for a tag only during discovery. Losing it on the confirmed
            // activation must end the job instead of leaving a write armed.
            if(!writer->confirmed && poller->state != Iso15693_3PollerStateActivated) {
                return SlixWriteSearching;
            }
            return SlixWriteReadFailed;
        }
        return slix_writer_identify(writer, poller);
    }

    switch(writer->state) {
    case SlixWriteScanning:
        if(event->type != Iso15693_3PollerEventTypeReady) return SlixWriteReadFailed;
        return slix_writer_scan(writer, poller);
    case SlixWriteWriting:
        if(event->type != Iso15693_3PollerEventTypeReady) {
            return writer->readback_pending ? SlixWriteVerifyFailed : SlixWriteFailed;
        }
        if(writer->readback_pending) return slix_writer_verify(writer, poller);
        return slix_writer_write(writer, poller);
    case SlixWriteVerifying:
        if(event->type != Iso15693_3PollerEventTypeReady) return SlixWriteVerifyFailed;
        return slix_writer_verify(writer, poller);
    default:
        // Preview and terminal states never initiate an exchange.
        return writer->state;
    }
}

SlixWriteStatus slix_writer_step(
    SlixWriter* writer,
    SlixPoller* poller,
    const Iso15693_3PollerEvent* event,
    SlixWriteProgress* progress) {
    return slix_writer_step_ex(writer, poller, event, progress, NULL);
}

SlixWriteStatus slix_writer_step_ex(
    SlixWriter* writer,
    SlixPoller* poller,
    const Iso15693_3PollerEvent* event,
    SlixWriteProgress* progress,
    SlixWriteExchange* exchange) {
    furi_check(writer);
    furi_check(poller);
    furi_check(event);
    furi_check(progress);

    writer->exchange = (SlixWriteExchange){0};
    writer->state = slix_writer_advance(writer, poller->iso15693_3_poller, event);
    if(exchange) *exchange = writer->exchange;
    *progress = writer->progress;
    return writer->state;
}
