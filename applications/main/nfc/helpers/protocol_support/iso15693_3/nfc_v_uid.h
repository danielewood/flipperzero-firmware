#pragma once
#include "nfc_v_guard.h"
#include "nfc_v_trace.h"

#include <nfc/protocols/iso15693_3/iso15693_3_poller.h>

/** Observations, never proof of a programmable tag. Sizes overlap ordinary ICs. */
typedef enum {
    NfcVUidUnknown,
    NfcVUidGen1,
    NfcVUidGen2,
    NfcVUidGen3,
} NfcVUidHint;

NfcVUidHint nfc_v_uid_hint(const Iso15693_3Data* tag);

typedef enum {
    NfcVUidScan,
    NfcVUidReview,
    NfcVUidArmed,
    NfcVUidVerify,
    NfcVUidIdentical,
    NfcVUidUnsupported,
    NfcVUidIncomplete,
    NfcVUidLocked,
    NfcVUidChanged,
    NfcVUidUnsafe,
    NfcVUidCancelled,
    NfcVUidUncertain,
    NfcVUidMismatch,
    NfcVUidSuccess,
    NfcVUidProtected,
    NfcVUidGuardError,
} NfcVUidStatus;

typedef struct NfcVUidJob NfcVUidJob;

/** Takes only a UID in display order. No source image, data writer or unlock state. */
NfcVUidJob* nfc_v_uid_alloc(const uint8_t* requested, size_t length);
void nfc_v_uid_set_trace(NfcVUidJob* job, NfcVTrace* trace);
const char* nfc_v_uid_evidence(NfcVUidHint hint);
void nfc_v_uid_free(NfcVUidJob* job);
const Iso15693_3Data* nfc_v_uid_before(const NfcVUidJob* job);
const uint8_t* nfc_v_uid_requested(const NfcVUidJob* job);
NfcVUidStatus nfc_v_uid_status(const NfcVUidJob* job);

/** Call only after a fresh deliberate hold on the selected generation's preview. */
bool nfc_v_uid_confirm(NfcVUidJob* job, NfcVUidHint generation, Storage* storage);
void nfc_v_uid_cancel(NfcVUidJob* job);

/** Once per fresh ISO 15693 activation, inside the poller callback. NULL means lost tag.
 * Stop the poller and cycle the field before each new invocation. */
NfcVUidStatus
    nfc_v_uid_process(NfcVUidJob* job, Iso15693_3Poller* poller, const Iso15693_3Data* live);
