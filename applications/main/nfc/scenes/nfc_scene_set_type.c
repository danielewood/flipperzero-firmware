#include "../nfc_app_i.h"

#include "../helpers/protocol_support/nfc_protocol_support_gui_common.h"
#include "../helpers/protocol_support/iso15693_3/nfc_v_template.h"

enum SubmenuIndex {
    SubmenuIndexGeneratorsStart,
    SubmenuIndexNFCA4 = NfcDataGeneratorTypeNum,
    SubmenuIndexNFCA7,
    SubmenuIndexNfcV256,
    SubmenuIndexNfcVVanity,
};

static void nfc_scene_set_type_init_edit_data(Iso14443_3aData* data, size_t uid_len) {
    // Easiest way to create a zero'd buffer of given length
    uint8_t* uid = calloc(1, uid_len);
    iso14443_3a_set_uid(data, uid, uid_len);
    free(uid);
}

void nfc_scene_set_type_on_enter(void* context) {
    NfcApp* instance = context;

    Submenu* submenu = instance->submenu;
    submenu_add_item(
        submenu,
        "NFC-A 7-bytes UID",
        SubmenuIndexNFCA7,
        nfc_protocol_support_common_submenu_callback,
        instance);
    submenu_add_item(
        submenu,
        "NFC-A 4-bytes UID",
        SubmenuIndexNFCA4,
        nfc_protocol_support_common_submenu_callback,
        instance);

    submenu_add_item(
        submenu,
        "NFC-V 256 B (virtual)",
        SubmenuIndexNfcV256,
        nfc_protocol_support_common_submenu_callback,
        instance);
    submenu_add_item(
        submenu,
        "NFC-V check vanity",
        SubmenuIndexNfcVVanity,
        nfc_protocol_support_common_submenu_callback,
        instance);

    FuriString* str = furi_string_alloc();
    for(size_t i = 0; i < NfcDataGeneratorTypeNum; i++) {
        furi_string_cat_str(str, nfc_data_generator_get_name(i));
        furi_string_replace_str(str, "Mifare", "MIFARE");

        submenu_add_item(
            submenu,
            furi_string_get_cstr(str),
            i,
            nfc_protocol_support_common_submenu_callback,
            instance);
        furi_string_reset(str);
    }
    furi_string_free(str);

    view_dispatcher_switch_to_view(instance->view_dispatcher, NfcViewMenu);
}

bool nfc_scene_set_type_on_event(void* context, SceneManagerEvent event) {
    NfcApp* instance = context;
    bool consumed = false;

    if(event.type == SceneManagerEventTypeCustom) {
        if(event.event == SubmenuIndexNFCA7) {
            nfc_scene_set_type_init_edit_data(instance->iso14443_3a_edit_data, 7);
            scene_manager_next_scene(instance->scene_manager, NfcSceneSetSak);
            consumed = true;
        } else if(event.event == SubmenuIndexNFCA4) {
            nfc_scene_set_type_init_edit_data(instance->iso14443_3a_edit_data, 4);
            scene_manager_next_scene(instance->scene_manager, NfcSceneSetSak);
            consumed = true;
        } else if(event.event == SubmenuIndexNfcV256) {
            Iso15693_3Data* data = nfc_v_template_alloc();
            nfc_device_set_data(instance->nfc_device, NfcProtocolIso15693_3, data);
            iso15693_3_free(data);
            scene_manager_next_scene(instance->scene_manager, NfcSceneSetUid);
            consumed = true;
        } else if(event.event == SubmenuIndexNfcVVanity) {
            scene_manager_next_scene(instance->scene_manager, NfcSceneVanity);
            consumed = true;
        } else if(event.event < NfcDataGeneratorTypeNum) {
            // Ignore a late poller event when Back leaves a scan in progress.
            nfc_data_generator_fill_data(event.event, instance->nfc_device);
            scene_manager_set_scene_state(
                instance->scene_manager, NfcSceneGenerateInfo, event.event);
            scene_manager_next_scene(instance->scene_manager, NfcSceneGenerateInfo);
            consumed = true;
        }
    }

    return consumed;
}

void nfc_scene_set_type_on_exit(void* context) {
    NfcApp* instance = context;

    submenu_reset(instance->submenu);
}
