#include <slix_write_plan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint8_t fixture_uid[] = {0xE0, 4, 1, 0x10, 0x11, 0x22, 0x33, 0x44};
static const uint8_t blank[112] = {};
static const uint8_t marker[112] = {[48] = 0x12, 0x34, 0x56, 0x78};
static const uint8_t larger[256] = {};

static unsigned checks;

#define CHECK(expr)                                                           \
    do {                                                                      \
        ++checks;                                                             \
        if(!(expr)) {                                                         \
            fprintf(stderr, "%s:%d failed: %s\n", __FILE__, __LINE__, #expr); \
            exit(EXIT_FAILURE);                                               \
        }                                                                     \
    } while(0)

static SlixPlanImage image(const uint8_t* bytes, SlixReadOrigin origin) {
    SlixPlanImage result = {
        .base_slix = true,
        .blocks = 28,
        .width = 4,
        .data = bytes,
        .length = 112,
        .origin = origin,
    };
    memcpy(result.uid, fixture_uid, 8);
    return result;
}

static void test_inputs(void) {
    SlixWritePlan p;
    SlixPlanImage s = image(marker, SlixReadSavedComplete);
    SlixPlanImage t = image(blank, SlixReadLiveComplete);
    uint8_t locks[28] = {0};
    CHECK(slix_plan_build(NULL, &s, &t, locks, 28) == SlixPlanInvalid);
    CHECK(slix_plan_build(&p, NULL, &t, locks, 28) == SlixPlanBadSource);
    CHECK(slix_plan_build(&p, &s, NULL, locks, 28) == SlixPlanBadTarget);
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(p.changed == (1U << 12) && p.conflicts == 0);
    CHECK(slix_plan_build(&p, &s, &t, NULL, 28) == SlixPlanUnknownLocks);
    CHECK(p.result == SlixPlanUnknownLocks && p.changed == 0 && p.conflicts == 0);
    CHECK(slix_plan_build(&p, &s, &t, locks, 27) == SlixPlanUnknownLocks);
    CHECK(slix_plan_build(&p, &s, &t, locks, 29) == SlixPlanUnknownLocks);
    locks[27] = 0x80;
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanUnknownLocks);
    locks[27] = 0;
    s.origin = SlixReadIncomplete;
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanBadSource);
    s.origin = SlixReadLegacyConfirmed;
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanReady);
    t.origin = SlixReadSavedComplete;
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanBadTarget);
    t.origin = SlixReadIncomplete;
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanBadTarget);
    t.origin = SlixReadLiveComplete;

    SlixPlanImage bad[10];
    for(size_t i = 0; i < 10; i++)
        bad[i] = t;
    bad[0].base_slix = false;
    bad[1].uid[3] = 0x08; /* SLIX2 indicator */
    bad[2].uid[2] = 0x02; /* SLIX-S */
    bad[3].uid[2] = 0x03; /* SLIX-L */
    bad[4].length = 111;
    bad[5].length = 113;
    bad[6].width = 8;
    bad[6].blocks = 14; /* Same byte count, different geometry */
    bad[7].data = NULL;
    bad[8].blocks = 64;
    bad[8].length = sizeof(larger);
    bad[8].data = larger;
    bad[9].uid[1] = 0;
    for(size_t i = 0; i < 10; i++) {
        CHECK(slix_plan_build(&p, &bad[i], &t, locks, 28) == SlixPlanBadSource);
        CHECK(slix_plan_build(&p, &s, &bad[i], locks, 28) == SlixPlanBadTarget);
    }
}

static void test_changes_and_locks(void) {
    SlixWritePlan p;
    uint8_t desired[112] = {0};
    uint8_t locks[28] = {0};
    SlixPlanImage s = image(desired, SlixReadLiveComplete);
    SlixPlanImage t = image(blank, SlixReadLiveComplete);
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanIdentical);
    CHECK(!p.changed && !p.conflicts);
    /* Hit every byte, including offsets 0, 108 and 111. */
    for(size_t offset = 0; offset < sizeof(desired); offset++) {
        size_t index = offset / 4;
        const uint32_t bit = 1U << index;
        desired[offset] = 0x81;
        locks[(index + 1) % 28] = 1;
        CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanReady);
        CHECK(p.changed == bit && p.conflicts == 0);
        locks[index] = 1;
        CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanLocked);
        CHECK(p.changed == bit && p.conflicts == bit);
        memset(locks, 0, sizeof(locks));
        desired[offset] = 0;
    }
    desired[0] = 1;
    desired[111] = 2;
    locks[27] = 1;
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanLocked);
    CHECK(p.changed == 0x08000001U && p.conflicts == 0x08000000U);
    memset(desired, 0xA5, sizeof(desired));
    memset(locks, 0, sizeof(locks));
    CHECK(slix_plan_build(&p, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(p.changed == 0x0FFFFFFFU);
}

static void test_revalidation_and_resume(void) {
    SlixWritePlan confirmed, fresh;
    uint8_t desired[112], current[112] = {0}, locks[28] = {0};
    memcpy(desired, marker, sizeof(desired));
    desired[108] = 0xA5;
    SlixPlanImage s = image(desired, SlixReadSavedComplete);
    SlixPlanImage t = image(current, SlixReadLiveComplete);
    t.uid[7] ^= 1;
    CHECK(slix_plan_build(&confirmed, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(memcmp(confirmed.uid, t.uid, 8) == 0);
    CHECK(memcmp(confirmed.desired, desired, 112) == 0);
    CHECK(memcmp(confirmed.before, current, 112) == 0);
    CHECK(!slix_plan_matches(&confirmed, &confirmed));
    CHECK(!slix_plan_matches(&confirmed, NULL));
    CHECK(slix_plan_build(&fresh, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(slix_plan_matches(&confirmed, &fresh));
    /* Same diff mask, different tag, payload, baseline or permissions. */
    t.uid[7] ^= 2;
    CHECK(slix_plan_build(&fresh, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(!slix_plan_matches(&confirmed, &fresh));
    t.uid[7] ^= 2;
    desired[48] ^= 1;
    CHECK(slix_plan_build(&fresh, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(!slix_plan_matches(&confirmed, &fresh));
    desired[48] ^= 1;
    current[48] = 0xFE;
    CHECK(slix_plan_build(&fresh, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(!slix_plan_matches(&confirmed, &fresh));
    current[48] = 0;
    locks[0] = 1;
    CHECK(slix_plan_build(&fresh, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(!slix_plan_matches(&confirmed, &fresh));
    locks[0] = 0;
    locks[27] = 1;
    CHECK(slix_plan_build(&fresh, &s, &t, locks, 28) == SlixPlanLocked);
    CHECK(!slix_plan_matches(&confirmed, &fresh));
    locks[27] = 0;
    /* An independent re-read finds the first intended block already present. */
    memcpy(current + 48, desired + 48, 4);
    CHECK(slix_plan_build(&fresh, &s, &t, locks, 28) == SlixPlanReady);
    CHECK(fresh.changed == (1U << 27) && !slix_plan_matches(&confirmed, &fresh));
    memcpy(current + 108, desired + 108, 4);
    CHECK(slix_plan_build(&fresh, &s, &t, locks, 28) == SlixPlanIdentical);
    CHECK(!slix_plan_matches(&confirmed, &fresh));
}

int main(void) {
    test_inputs();
    test_changes_and_locks();
    test_revalidation_and_resume();
    printf("PASS  %u C checks on inputs, changed blocks, locks, revalidation and retry\n", checks);
    return 0;
}
