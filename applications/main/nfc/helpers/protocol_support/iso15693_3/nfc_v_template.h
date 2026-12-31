#pragma once

#include <nfc/protocols/iso15693_3/iso15693_3.h>

/** Allocate a synthetic NFC-V image for the manual editor. Free with iso15693_3_free. */
Iso15693_3Data* nfc_v_template_alloc(void);

typedef enum {
    NfcVVanityReady,
    NfcVVanityWrongSize,
    NfcVVanityIncomplete,
    NfcVVanityLocked,
    NfcVVanityNotBlank,
    NfcVVanityMatches,
} NfcVVanityStatus;

/** Read-only comparison against a decorative suffix. Cannot identify UID programmability. */
NfcVVanityStatus
    nfc_v_vanity_preview(const Iso15693_3Data* tag, const uint8_t suffix[6], uint8_t proposed[8]);
