#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SLIX_PLAN_BLOCKS 28U
#define SLIX_PLAN_WIDTH  4U
#define SLIX_PLAN_BYTES  (SLIX_PLAN_BLOCKS * SLIX_PLAN_WIDTH)

/* Never derive these states from buffer allocation or an all-zero image. */
typedef enum {
    SlixReadIncomplete = 0,
    SlixReadLiveComplete,
    SlixReadSavedComplete,
    SlixReadLegacyConfirmed,
} SlixReadOrigin;

typedef struct {
    bool base_slix; /* Caller checked slix_get_type() == SlixTypeSlix. */
    uint8_t uid[8]; /* Display order. */
    size_t blocks;
    size_t width;
    const uint8_t* data;
    size_t length;
    SlixReadOrigin origin;
} SlixPlanImage;

typedef enum {
    SlixPlanInvalid = 0,
    SlixPlanBadSource,
    SlixPlanBadTarget,
    SlixPlanUnknownLocks,
    SlixPlanLocked,
    SlixPlanIdentical,
    SlixPlanReady,
} SlixPlanResult;

/* An owned snapshot. Bit i represents block i, including bit 27. */
typedef struct {
    SlixPlanResult result;
    uint32_t changed;
    uint32_t conflicts;
    uint8_t uid[8];
    uint8_t before[SLIX_PLAN_BYTES];
    uint8_t desired[SLIX_PLAN_BYTES];
    uint8_t locks[SLIX_PLAN_BLOCKS];
} SlixWritePlan;

#ifdef __cplusplus
extern "C" {
#endif

/* Pass NULL for an unsuccessful live status query. Use a distinct output object.
 * Only SlixPlanReady can go to confirmation. A plan never authorizes RF on its own. */
SlixPlanResult slix_plan_build(
    SlixWritePlan* out,
    const SlixPlanImage* source,
    const SlixPlanImage* target,
    const uint8_t* live_status,
    size_t status_count);

/* Compare a confirmed snapshot against a second, freshly built plan. */
bool slix_plan_matches(const SlixWritePlan* confirmed, const SlixWritePlan* fresh);

#ifdef __cplusplus
}
#endif
