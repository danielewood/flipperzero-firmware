#include "slix_write_plan.h"

#include <string.h>

static bool slix_plan_valid_image(const SlixPlanImage* image) {
    return image && image->base_slix && image->uid[0] == 0xE0 && image->uid[1] == 0x04 &&
           image->uid[2] == 0x01 && (image->uid[3] & 0x18U) == 0x10U &&
           image->blocks == SLIX_PLAN_BLOCKS && image->width == SLIX_PLAN_WIDTH && image->data &&
           image->length == SLIX_PLAN_BYTES;
}

SlixPlanResult slix_plan_build(
    SlixWritePlan* out,
    const SlixPlanImage* source,
    const SlixPlanImage* target,
    const uint8_t* live_status,
    size_t status_count) {
    if(!out) return SlixPlanInvalid;
    memset(out, 0, sizeof(*out));

    if(!slix_plan_valid_image(source) ||
       (source->origin != SlixReadLiveComplete && source->origin != SlixReadSavedComplete &&
        source->origin != SlixReadLegacyConfirmed)) {
        out->result = SlixPlanBadSource;
    } else if(!slix_plan_valid_image(target) || target->origin != SlixReadLiveComplete) {
        out->result = SlixPlanBadTarget;
    } else if(!live_status || status_count != SLIX_PLAN_BLOCKS) {
        out->result = SlixPlanUnknownLocks;
    } else {
        /* Validate the whole map, including blocks that would stay unchanged. */
        for(size_t i = 0; i < SLIX_PLAN_BLOCKS; ++i) {
            if(live_status[i] > 1U) {
                out->result = SlixPlanUnknownLocks;
                return out->result;
            }
        }

        memcpy(out->uid, target->uid, sizeof(out->uid));
        memcpy(out->before, target->data, sizeof(out->before));
        memcpy(out->desired, source->data, sizeof(out->desired));
        memcpy(out->locks, live_status, sizeof(out->locks));
        for(size_t i = 0; i < SLIX_PLAN_BLOCKS; ++i) {
            const size_t offset = i * SLIX_PLAN_WIDTH;
            if(memcmp(out->desired + offset, out->before + offset, SLIX_PLAN_WIDTH) == 0) {
                continue;
            }
            const uint32_t bit = UINT32_C(1) << i;
            out->changed |= bit;
            if(out->locks[i]) out->conflicts |= bit;
        }
        if(out->conflicts) {
            out->result = SlixPlanLocked;
        } else {
            out->result = out->changed ? SlixPlanReady : SlixPlanIdentical;
        }
    }
    return out->result;
}

bool slix_plan_matches(const SlixWritePlan* confirmed, const SlixWritePlan* fresh) {
    return confirmed && fresh && confirmed != fresh && confirmed->result == SlixPlanReady &&
           fresh->result == SlixPlanReady && confirmed->changed != 0 &&
           confirmed->changed == fresh->changed && !confirmed->conflicts && !fresh->conflicts &&
           memcmp(confirmed->uid, fresh->uid, sizeof(confirmed->uid)) == 0 &&
           memcmp(confirmed->before, fresh->before, sizeof(confirmed->before)) == 0 &&
           memcmp(confirmed->desired, fresh->desired, sizeof(confirmed->desired)) == 0 &&
           memcmp(confirmed->locks, fresh->locks, sizeof(confirmed->locks)) == 0;
}
