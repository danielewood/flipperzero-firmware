#pragma once

#include <storage/storage.h>
#include <nfc/protocols/slix/slix_poller.h>

typedef enum {
    NfcVGuardUnavailable,
    NfcVGuardProtected,
    NfcVGuardClear,
} NfcVGuard;

// All calls are made on the app thread with the poller stopped.
NfcVGuard nfc_v_guard_check(Storage* storage, const uint8_t* uid);
bool nfc_v_guard_change(Storage* storage, const uint8_t* uid, bool protect);
NfcVGuard nfc_v_guard_confirm_data(
    Storage* storage,
    SlixWriter* writer,
    const SlixWriteProgress* preview);
