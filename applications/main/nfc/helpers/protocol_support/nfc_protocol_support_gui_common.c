#include "nfc_protocol_support_gui_common.h"
#include "iso15693_3/nfc_v_template.h"

#include "nfc/nfc_app_i.h"

void nfc_protocol_support_common_submenu_callback(void* context, uint32_t index) {
    furi_assert(context);
    NfcApp* instance = context;
    view_dispatcher_send_custom_event(instance->view_dispatcher, index);
}

void nfc_protocol_support_common_widget_callback(
    GuiButtonType result,
    InputType type,
    void* context) {
    furi_assert(context);
    NfcApp* instance = context;
    if(type == InputTypeShort) {
        view_dispatcher_send_custom_event(instance->view_dispatcher, result);
    }
}

void nfc_protocol_support_common_byte_input_done_callback(void* context) {
    furi_assert(context);
    NfcApp* instance = context;
    view_dispatcher_send_custom_event(instance->view_dispatcher, NfcCustomEventByteInputDone);
}

void nfc_protocol_support_nfc_v_uid_changed(void* context) {
    NfcApp* instance = context;
    // ByteInput holds its model lock here. Refresh the existing header buffer in place.
    const bool slix = nfc_v_uid_has_slix_prefix(instance->byte_input_store);
    nfc_text_store_set(instance, "UID E0 + %s", slix ? "SLIX prefix" : "Other prefix");
}

void nfc_protocol_support_common_text_input_done_callback(void* context) {
    NfcApp* instance = context;

    view_dispatcher_send_custom_event(instance->view_dispatcher, NfcCustomEventTextInputDone);
}

void nfc_protocol_support_common_on_enter_empty(NfcApp* instance) {
    UNUSED(instance);
}

bool nfc_protocol_support_common_on_event_empty(NfcApp* instance, SceneManagerEvent event) {
    UNUSED(instance);
    UNUSED(event);
    return event.type != SceneManagerEventTypeBack;
}
