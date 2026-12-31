#include "../nfc_app_i.h"

enum SubmenuIndex {
    SubmenuIndexReadCardType,
    SubmenuIndexMfClassicKeys,
    SubmenuIndexMfUltralightCKeys,
    SubmenuIndexMfUltralightUnlock,
    SubmenuIndexSlixUnlock,
    SubmenuIndexIdentifyNfcV,
    SubmenuIndexDiagnostics,
};

void nfc_scene_extra_actions_submenu_callback(void* context, uint32_t index) {
    NfcApp* instance = context;

    view_dispatcher_send_custom_event(instance->view_dispatcher, index);
}

void nfc_scene_extra_actions_on_enter(void* context) {
    NfcApp* instance = context;
    Submenu* submenu = instance->submenu;

    submenu_add_item(
        submenu,
        "Read Specific Card Type",
        SubmenuIndexReadCardType,
        nfc_scene_extra_actions_submenu_callback,
        instance);
    submenu_add_item(
        submenu,
        "Identify NFC-V tag",
        SubmenuIndexIdentifyNfcV,
        nfc_scene_extra_actions_submenu_callback,
        instance);
    submenu_add_item(
        submenu,
        instance->nfc_v_log_failed ? "NFC-V log failed" :
        instance->nfc_v_logging    ? "NFC-V log ON" :
                                     "NFC-V log OFF",
        SubmenuIndexDiagnostics,
        nfc_scene_extra_actions_submenu_callback,
        instance);
    submenu_add_item(
        submenu,
        "MIFARE Classic Keys",
        SubmenuIndexMfClassicKeys,
        nfc_scene_extra_actions_submenu_callback,
        instance);
    submenu_add_item(
        submenu,
        "MIFARE Ultralight C Keys",
        SubmenuIndexMfUltralightCKeys,
        nfc_scene_extra_actions_submenu_callback,
        instance);
    submenu_add_item(
        submenu,
        "Unlock NTAG/Ultralight",
        SubmenuIndexMfUltralightUnlock,
        nfc_scene_extra_actions_submenu_callback,
        instance);
    submenu_add_item(
        submenu,
        "Unlock SLIX-L",
        SubmenuIndexSlixUnlock,
        nfc_scene_extra_actions_submenu_callback,
        instance);
    submenu_set_selected_item(
        submenu, scene_manager_get_scene_state(instance->scene_manager, NfcSceneExtraActions));
    view_dispatcher_switch_to_view(instance->view_dispatcher, NfcViewMenu);
}

bool nfc_scene_extra_actions_on_event(void* context, SceneManagerEvent event) {
    NfcApp* instance = context;
    bool consumed = false;

    if(event.type == SceneManagerEventTypeCustom) {
        if(event.event == SubmenuIndexDiagnostics) {
            DialogMessage* dialog = dialog_message_alloc();
            dialog_message_set_header(
                dialog,
                instance->nfc_v_logging ? "Stop NFC-V log?" : "Log NFC-V session?",
                64,
                1,
                AlignCenter,
                AlignTop);
            dialog_message_set_text(
                dialog,
                instance->nfc_v_log_failed ?
                    "Log failed. Check SD.\n/ext/nfc/nfcv.log\nRetry logging?" :
                    "Timing and errors\n/ext/nfc/nfcv.log\nUntil NFC app closes",
                64,
                14,
                AlignCenter,
                AlignTop);
            dialog_message_set_buttons(
                dialog, "Back", NULL, instance->nfc_v_logging ? "Stop" : "Enable");
            if(dialog_message_show(instance->dialogs, dialog) == DialogMessageButtonRight) {
                instance->nfc_v_logging = !instance->nfc_v_logging;
                instance->nfc_v_log_failed = false;
                submenu_change_item_label(
                    instance->submenu,
                    SubmenuIndexDiagnostics,
                    instance->nfc_v_logging ? "NFC-V log ON" : "NFC-V log OFF");
            }
            dialog_message_free(dialog);
            consumed = true;
        } else if(event.event == SubmenuIndexIdentifyNfcV) {
            scene_manager_set_scene_state(instance->scene_manager, NfcSceneWriteUid, 0);
            scene_manager_next_scene(instance->scene_manager, NfcSceneWriteUid);
            consumed = true;
        } else if(event.event == SubmenuIndexMfClassicKeys) {
            scene_manager_next_scene(instance->scene_manager, NfcSceneMfClassicKeys);
            consumed = true;
        } else if(event.event == SubmenuIndexMfUltralightCKeys) {
            scene_manager_next_scene(instance->scene_manager, NfcSceneMfUltralightCKeys);
            consumed = true;
        } else if(event.event == SubmenuIndexMfUltralightUnlock) {
            mf_ultralight_auth_reset(instance->mf_ul_auth);
            scene_manager_next_scene(instance->scene_manager, NfcSceneMfUltralightUnlockMenu);
            consumed = true;
        } else if(event.event == SubmenuIndexReadCardType) {
            scene_manager_next_scene(instance->scene_manager, NfcSceneSelectProtocol);
            consumed = true;
        } else if(event.event == SubmenuIndexSlixUnlock) {
            scene_manager_next_scene(instance->scene_manager, NfcSceneSlixUnlockMenu);
            consumed = true;
        }
        scene_manager_set_scene_state(instance->scene_manager, NfcSceneExtraActions, event.event);
    }

    return consumed;
}

void nfc_scene_extra_actions_on_exit(void* context) {
    NfcApp* instance = context;

    submenu_reset(instance->submenu);
}
