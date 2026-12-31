#include "../nfc_app_i.h"
#include "../helpers/protocol_support/iso15693_3/nfc_v_template.h"
#include "../helpers/protocol_support/nfc_protocol_support_gui_common.h"

#include <nfc/protocols/iso15693_3/iso15693_3_poller.h>
#include <string.h>

static NfcCommand nfc_scene_vanity_callback(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso15693_3);
    NfcApp* instance = context;
    const Iso15693_3PollerEvent* activation = event.event_data;
    if(activation->type == Iso15693_3PollerEventTypeError &&
       (activation->data->error == Iso15693_3ErrorTimeout ||
        activation->data->error == Iso15693_3ErrorNotPresent)) {
        return NfcCommandContinue;
    }

    view_dispatcher_send_custom_event(
        instance->view_dispatcher,
        activation->type == Iso15693_3PollerEventTypeReady ? NfcCustomEventPollerSuccess :
                                                             NfcCustomEventPollerFailure);
    return NfcCommandStop;
}

static void nfc_scene_vanity_button(GuiButtonType button, InputType type, void* context) {
    NfcApp* instance = context;
    if(type != InputTypeShort) return;
    if(button == GuiButtonTypeLeft) {
        view_dispatcher_send_custom_event(instance->view_dispatcher, NfcCustomEventRetry);
    } else if(button == GuiButtonTypeCenter) {
        view_dispatcher_send_custom_event(instance->view_dispatcher, GuiButtonTypeCenter);
    } else if(button == GuiButtonTypeRight) {
        view_dispatcher_send_custom_event(instance->view_dispatcher, NfcCustomEventViewExit);
    }
}

static void nfc_scene_vanity_append_uid(FuriString* text, const uint8_t* uid) {
    for(size_t i = 0; i < ISO15693_3_UID_SIZE; ++i) {
        furi_string_cat_printf(text, "%02X", uid[i]);
    }
}

static void nfc_scene_vanity_format(
    FuriString* text,
    const Iso15693_3Data* tag,
    uint8_t uid[ISO15693_3_UID_SIZE]) {
    uint8_t proposed[ISO15693_3_UID_SIZE];
    const NfcVVanityStatus status = nfc_v_vanity_preview(tag, uid + 1, proposed);
    furi_string_set(text, "Now ");
    nfc_scene_vanity_append_uid(text, tag->uid);
    switch(status) {
    case NfcVVanityReady:
    case NfcVVanityMatches:
        memcpy(uid, proposed, ISO15693_3_UID_SIZE);
        furi_string_cat(text, "\nPlan ");
        nfc_scene_vanity_append_uid(text, proposed);
        furi_string_cat(
            text, status == NfcVVanityMatches ? "\nUID already matches." : "\nPreview only.");
        break;
    case NfcVVanityWrongSize:
        furi_string_cat(text, "\nNeeds 64 blocks\nof 4 bytes each.");
        break;
    case NfcVVanityIncomplete:
        furi_string_cat(
            text,
            tag->uid[0] != 0xE0 ? "\nUnexpected UID prefix." :
                                  "\nMissing tag info, data\nor block lock status.");
        break;
    case NfcVVanityLocked:
        furi_string_cat(text, "\nA block is locked.");
        break;
    case NfcVVanityNotBlank:
        furi_string_cat(text, "\nUser memory has data.");
        break;
    }
}

static void nfc_scene_vanity_show(NfcApp* instance, NfcView view) {
    scene_manager_set_scene_state(instance->scene_manager, NfcSceneVanity, view);
    view_dispatcher_switch_to_view(instance->view_dispatcher, view);
}

static void nfc_scene_vanity_edit(NfcApp* instance) {
    widget_reset(instance->widget);
    instance->byte_input_store[0] = 0xE0;
    nfc_protocol_support_nfc_v_uid_changed(instance);
    byte_input_set_header_text(instance->byte_input, instance->text_store);
    byte_input_set_result_callback(
        instance->byte_input,
        nfc_protocol_support_common_byte_input_done_callback,
        nfc_protocol_support_nfc_v_uid_changed,
        instance,
        instance->byte_input_store + 1,
        NFC_VANITY_SUFFIX_SIZE);
    nfc_scene_vanity_show(instance, NfcViewByteInput);
}

static void nfc_scene_vanity_scan(NfcApp* instance) {
    // Invalidate the last candidate while retaining the suffix for a second scan.
    instance->byte_input_store[0] = 0;
    widget_reset(instance->widget);
    popup_reset(instance->popup);
    popup_set_header(instance->popup, "Read-only UID check", 64, 8, AlignCenter, AlignTop);
    popup_set_text(
        instance->popup,
        "Hold one NFC-V tag still.\nOnly E0 stays fixed.",
        64,
        27,
        AlignCenter,
        AlignTop);
    nfc_scene_vanity_show(instance, NfcViewPopup);
    nfc_blink_read_start(instance);

    // Use only standard NFC-V activation. No protocol detection or saved device data.
    instance->poller = nfc_poller_alloc(instance->nfc, NfcProtocolIso15693_3);
    nfc_poller_start(instance->poller, nfc_scene_vanity_callback, instance);
}

void nfc_scene_vanity_on_enter(void* context) {
    NfcApp* instance = context;
    instance->poller = NULL;
    memset(instance->byte_input_store, 0, ISO15693_3_UID_SIZE);
    nfc_scene_vanity_edit(instance);
}

bool nfc_scene_vanity_on_event(void* context, SceneManagerEvent event) {
    NfcApp* instance = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    const NfcView view = scene_manager_get_scene_state(instance->scene_manager, NfcSceneVanity);
    if((view == NfcViewByteInput && event.event == NfcCustomEventByteInputDone) ||
       (view == NfcViewWidget && event.event == NfcCustomEventRetry)) {
        nfc_scene_vanity_scan(instance);
        return true;
    }
    if(view == NfcViewWidget && event.event == NfcCustomEventViewExit) {
        nfc_scene_vanity_edit(instance);
        return true;
    }
    if(view == NfcViewWidget && event.event == GuiButtonTypeCenter &&
       instance->byte_input_store[0] == 0xE0) {
        // Take only the proposed UID into the normal editor for a new virtual file.
        Iso15693_3Data* data = nfc_v_template_alloc();
        iso15693_3_set_uid(data, instance->byte_input_store, ISO15693_3_UID_SIZE);
        nfc_device_set_data(instance->nfc_device, NfcProtocolIso15693_3, data);
        iso15693_3_free(data);
        scene_manager_next_scene(instance->scene_manager, NfcSceneSetUid);
        return true;
    }
    if(!instance->poller || (event.event != NfcCustomEventPollerSuccess &&
                             event.event != NfcCustomEventPollerFailure)) {
        return false;
    }

    // Join before inspecting the fresh activation. Keep the poller alive until formatting ends.
    nfc_poller_stop(instance->poller);
    nfc_blink_stop(instance);
    FuriString* text = instance->text_box_store;
    if(event.event == NfcCustomEventPollerSuccess) {
        nfc_scene_vanity_format(
            text, nfc_poller_get_data(instance->poller), instance->byte_input_store);
    } else {
        furi_string_set(text, "Read failed.\nHold one tag still.");
    }
    nfc_poller_free(instance->poller);
    instance->poller = NULL;

    Widget* widget = instance->widget;
    widget_add_string_element(
        widget, 64, 2, AlignCenter, AlignTop, FontPrimary, "Read-only UID check");
    widget_add_string_multiline_element(
        widget, 64, 15, AlignCenter, AlignTop, FontSecondary, furi_string_get_cstr(text));
    widget_add_button_element(
        widget, GuiButtonTypeLeft, "Retry", nfc_scene_vanity_button, instance);
    if(instance->byte_input_store[0] == 0xE0) {
        widget_add_button_element(
            widget, GuiButtonTypeCenter, "Virtual", nfc_scene_vanity_button, instance);
    }
    widget_add_button_element(
        widget, GuiButtonTypeRight, "Edit", nfc_scene_vanity_button, instance);
    nfc_scene_vanity_show(instance, NfcViewWidget);
    return true;
}

void nfc_scene_vanity_on_exit(void* context) {
    NfcApp* instance = context;
    if(instance->poller) {
        nfc_poller_stop(instance->poller);
        nfc_poller_free(instance->poller);
        instance->poller = NULL;
        nfc_blink_stop(instance);
    }
    byte_input_set_result_callback(instance->byte_input, NULL, NULL, NULL, NULL, 0);
    byte_input_set_header_text(instance->byte_input, "");
    memset(instance->byte_input_store, 0, ISO15693_3_UID_SIZE);
    widget_reset(instance->widget);
    popup_reset(instance->popup);
    furi_string_reset(instance->text_box_store);
}
