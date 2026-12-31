#include "../nfc_app_i.h"
#include "../helpers/protocol_support/iso15693_3/nfc_v_guard.h"

static void nfc_guard_button(GuiButtonType button, InputType type, void* context) {
    NfcApp* app = context;
    if(button == GuiButtonTypeLeft && type == InputTypeShort) {
        view_dispatcher_send_custom_event(app->view_dispatcher, NfcCustomEventViewExit);
    } else if(button == GuiButtonTypeRight && type == InputTypeShort) {
        view_dispatcher_send_custom_event(app->view_dispatcher, NfcCustomEventProtect);
    } else if(button == GuiButtonTypeCenter) {
        if(type == InputTypeLong && app->nfc_v_guard_held)
            view_dispatcher_send_custom_event(app->view_dispatcher, NfcCustomEventUnprotect);
        app->nfc_v_guard_held = type == InputTypePress;
    }
}

static const uint8_t* nfc_guard_uid(NfcApp* app) {
    NfcProtocol protocol = nfc_device_get_protocol(app->nfc_device);
    if(protocol != NfcProtocolSlix && protocol != NfcProtocolIso15693_3) return NULL;
    size_t length;
    const uint8_t* uid = nfc_device_get_uid(app->nfc_device, &length);
    return length == ISO15693_3_UID_SIZE ? uid : NULL;
}

void nfc_scene_tag_protection_on_enter(void* context) {
    NfcApp* app = context;
    const uint8_t* uid = nfc_guard_uid(app);
    NfcVGuard state = nfc_v_guard_check(app->storage, uid);
    scene_manager_set_scene_state(app->scene_manager, NfcSceneTagProtection, state);
    app->nfc_v_guard_held = false;
    bool protected = state == NfcVGuardProtected;
    Widget* widget = app->widget;
    widget_reset(widget);
    widget_add_string_element(
        widget,
        64,
        1,
        AlignCenter,
        AlignTop,
        FontPrimary,
        protected               ? "Tag protected" :
        state == NfcVGuardClear ? "Protect this UID?" :
                                  "Check SD card");
    FuriString* text = app->text_box_store;
    furi_string_reset(text);
    if(state == NfcVGuardUnavailable) {
        furi_string_set(text, "Cannot read protection.\nWrites blocked.");
    } else {
        for(size_t i = 0; i < ISO15693_3_UID_SIZE; i++)
            furi_string_cat_printf(text, "%02X", uid[i]);
        furi_string_cat(
            text,
            protected ? "\nUID and data writes\nblocked on this device." :
                        "\nBlock UID and data\nwrites on this device.");
    }
    widget_add_string_multiline_element(
        widget, 64, 14, AlignCenter, AlignTop, FontSecondary, furi_string_get_cstr(text));
    if(protected) {
        widget_add_button_element(
            widget, GuiButtonTypeCenter, "Hold OK to remove", nfc_guard_button, app);
    } else {
        widget_add_button_element(widget, GuiButtonTypeLeft, "Back", nfc_guard_button, app);
        if(state == NfcVGuardClear)
            widget_add_button_element(
                widget, GuiButtonTypeRight, "Protect", nfc_guard_button, app);
    }
    view_dispatcher_switch_to_view(app->view_dispatcher, NfcViewWidget);
}

bool nfc_scene_tag_protection_on_event(void* context, SceneManagerEvent event) {
    NfcApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    if(event.event == NfcCustomEventViewExit) {
        scene_manager_previous_scene(app->scene_manager);
        return true;
    }
    NfcVGuard state = scene_manager_get_scene_state(app->scene_manager, NfcSceneTagProtection);
    bool protect = state == NfcVGuardClear && event.event == NfcCustomEventProtect;
    bool remove = state == NfcVGuardProtected && event.event == NfcCustomEventUnprotect;
    if(!protect && !remove) return false;
    if(!nfc_v_guard_change(app->storage, nfc_guard_uid(app), protect)) {
        dialog_message_show_storage_error(app->dialogs, "Check protection\nand SD card.");
    }
    nfc_scene_tag_protection_on_enter(app);
    return true;
}

void nfc_scene_tag_protection_on_exit(void* context) {
    NfcApp* app = context;
    app->nfc_v_guard_held = false;
    widget_reset(app->widget);
    furi_string_reset(app->text_box_store);
}
