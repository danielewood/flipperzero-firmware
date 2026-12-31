#pragma once

#include <nfc/protocols/iso15693_3/iso15693_3.h>

#define NFC_VANITY_SUFFIX_SIZE (ISO15693_3_UID_SIZE - 1U)

/** Allocate a synthetic NFC-V image for the manual editor. Free with iso15693_3_free. */
Iso15693_3Data* nfc_v_template_alloc(void);

/** Check only the UID pattern used by the base SLIX detector. Does not check geometry. */
bool nfc_v_uid_has_slix_prefix(const uint8_t uid[ISO15693_3_UID_SIZE]);

/** Keep SLIX metadata only when the loader will interpret both UIDs the same way. */
bool nfc_v_uid_keep_slix(const uint8_t* original, const uint8_t* edited);

typedef enum {
    NfcVVanityReady,
    NfcVVanityWrongSize,
    NfcVVanityIncomplete,
    NfcVVanityLocked,
    NfcVVanityNotBlank,
    NfcVVanityMatches,
} NfcVVanityStatus;

/** Read-only comparison against a decorative suffix. Cannot identify UID programmability. */
NfcVVanityStatus nfc_v_vanity_preview(
    const Iso15693_3Data* tag,
    const uint8_t suffix[NFC_VANITY_SUFFIX_SIZE],
    uint8_t proposed[ISO15693_3_UID_SIZE]);
