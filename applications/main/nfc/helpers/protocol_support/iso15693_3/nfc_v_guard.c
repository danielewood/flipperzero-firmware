#include "nfc_v_guard.h"
#include <stdio.h>

// A single directory entry protects a UID across renames and saved copies.
// Even an empty or damaged marker counts as protected. No list to rewrite.
#define NFC_V_FOLDER    EXT_PATH("nfc")
#define NFC_V_MARKER    NFC_V_FOLDER "/.protect-"
#define NFC_V_PATH_SIZE (sizeof(NFC_V_MARKER) + 2 * ISO15693_3_UID_SIZE)

static void nfc_v_guard_path(char* path, const uint8_t* uid) {
    snprintf(
        path,
        NFC_V_PATH_SIZE,
        NFC_V_MARKER "%02X%02X%02X%02X%02X%02X%02X%02X",
        uid[0],
        uid[1],
        uid[2],
        uid[3],
        uid[4],
        uid[5],
        uid[6],
        uid[7]);
}

NfcVGuard nfc_v_guard_check(Storage* storage, const uint8_t* uid) {
    if(!storage || !uid || uid[0] != 0xE0) return NfcVGuardUnavailable;
    char path[NFC_V_PATH_SIZE];
    nfc_v_guard_path(path, uid);
    FS_Error result = storage_common_stat(storage, path, NULL);
    if(result == FSE_OK) return NfcVGuardProtected;
    FileInfo folder;
    if(result != FSE_NOT_EXIST || storage_common_stat(storage, NFC_V_FOLDER, &folder) != FSE_OK ||
       !file_info_is_dir(&folder))
        return NfcVGuardUnavailable;
    return NfcVGuardClear;
}

bool nfc_v_guard_change(Storage* storage, const uint8_t* uid, bool protect) {
    NfcVGuard before = protect ? NfcVGuardClear : NfcVGuardProtected;
    if(nfc_v_guard_check(storage, uid) != before) return false;
    char path[NFC_V_PATH_SIZE];
    nfc_v_guard_path(path, uid);
    if(protect) {
        File* file = storage_file_alloc(storage);
        bool ok = storage_file_open(file, path, FSAM_WRITE, FSOM_CREATE_NEW) &&
                  storage_file_sync(file);
        ok = storage_file_close(file) && ok;
        storage_file_free(file);
        if(!ok) return false;
    } else if(storage_common_remove(storage, path) != FSE_OK)
        return false;
    return nfc_v_guard_check(storage, uid) == (protect ? NfcVGuardProtected : NfcVGuardClear);
}

NfcVGuard nfc_v_guard_confirm_data(
    Storage* storage,
    SlixWriter* writer,
    const SlixWriteProgress* preview) {
    NfcVGuard status = nfc_v_guard_check(storage, preview->uid);
    if(status == NfcVGuardClear) slix_writer_confirm(writer);
    return status;
}
