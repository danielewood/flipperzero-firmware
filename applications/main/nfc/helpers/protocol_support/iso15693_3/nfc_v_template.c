#include "nfc_v_template.h"

#include <nfc/protocols/slix/slix.h>
#include <string.h>

static SlixType nfc_v_uid_type(const uint8_t* uid) {
    if(uid[0] != 0xE0) return SlixTypeUnknown;
    Iso15693_3Data iso = {};
    memcpy(iso.uid, uid, sizeof(iso.uid));
    const SlixData candidate = {.iso15693_3_data = &iso};
    return slix_get_type(&candidate);
}

bool nfc_v_uid_has_slix_prefix(const uint8_t uid[ISO15693_3_UID_SIZE]) {
    return nfc_v_uid_type(uid) == SlixTypeSlix;
}

bool nfc_v_uid_keep_slix(const uint8_t* original, const uint8_t* edited) {
    const SlixType type = nfc_v_uid_type(original);
    // SLIX2 signatures are tied to the original identifier.
    if(type == SlixTypeSlix2 && memcmp(original, edited, ISO15693_3_UID_SIZE)) return false;
    return type < SlixTypeCount && type == nfc_v_uid_type(edited);
}

Iso15693_3Data* nfc_v_template_alloc(void) {
    Iso15693_3Data* data = iso15693_3_alloc();
    iso15693_3_reset(data);
    data->uid[0] = 0xE0;
    data->system_info = (Iso15693_3SystemInfo){
        .flags = ISO15693_3_SYSINFO_FLAG_MEMORY | ISO15693_3_SYSINFO_FLAG_AFI |
                 ISO15693_3_SYSINFO_FLAG_DSFID,
        .block_count = 64,
        .block_size = 4,
    };
    const size_t blocks = data->system_info.block_count;
    const size_t bytes = blocks * data->system_info.block_size;
    simple_array_init(data->block_data, bytes);
    simple_array_init(data->block_security, blocks);
    memset(simple_array_get_data(data->block_data), 0, bytes);
    memset(simple_array_get_data(data->block_security), 0, blocks);
    // Leave both capture flags clear. This emulation image has never been read over RF.
    return data;
}

NfcVVanityStatus nfc_v_vanity_preview(
    const Iso15693_3Data* tag,
    const uint8_t suffix[NFC_VANITY_SUFFIX_SIZE],
    uint8_t proposed[ISO15693_3_UID_SIZE]) {
    memset(proposed, 0, ISO15693_3_UID_SIZE);
    if(!tag || !suffix || tag->uid[0] != 0xE0 ||
       !(tag->system_info.flags & ISO15693_3_SYSINFO_FLAG_MEMORY)) {
        return NfcVVanityIncomplete;
    }
    if(tag->system_info.block_count != 64 || tag->system_info.block_size != 4) {
        return NfcVVanityWrongSize;
    }
    if(tag->read_state != Iso15693_3ReadComplete || !tag->security_complete || !tag->block_data ||
       simple_array_get_count(tag->block_data) != 256 || !tag->block_security ||
       simple_array_get_count(tag->block_security) != 64) {
        return NfcVVanityIncomplete;
    }
    const uint8_t* locks = simple_array_cget_data(tag->block_security);
    const uint8_t* bytes = simple_array_cget_data(tag->block_data);
    for(size_t i = 0; i < 64; ++i) {
        if(locks[i] != 0) return NfcVVanityLocked;
    }
    for(size_t i = 0; i < 256; ++i) {
        if(bytes[i] != 0) return NfcVVanityNotBlank;
    }
    proposed[0] = 0xE0;
    memcpy(proposed + 1, suffix, NFC_VANITY_SUFFIX_SIZE);
    return memcmp(tag->uid, proposed, ISO15693_3_UID_SIZE) == 0 ? NfcVVanityMatches :
                                                                  NfcVVanityReady;
}
