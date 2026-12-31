#include "../nfc_app_i.h"
#include "../helpers/protocol_support/iso15693_3/nfc_v_template.h"
#include "../helpers/protocol_support/nfc_protocol_support_gui_common.h"
#include <notification/notification_messages.h>
#include <string.h>

// A saved UID edit never uses the rename path (which deletes the old file),
// never alters a shadow, and never opens a poller.
static bool nfc_uid_copy_generic(NfcApp* app) {
    if(nfc_device_get_protocol(app->nfc_device) != NfcProtocolSlix) return false;
    size_t length;
    const uint8_t* original = nfc_device_get_uid(app->nfc_device, &length);
    return length != ISO15693_3_UID_SIZE || !nfc_v_uid_keep_slix(original, app->byte_input_store);
}

void nfc_scene_uid_copy_on_enter(void* context) {
    NfcApp* app = context;
    name_generator_make_auto(app->text_store, NFC_TEXT_STORE_SIZE, NFC_APP_FILENAME_PREFIX);
    text_input_set_header_text(
        app->text_input, nfc_uid_copy_generic(app) ? "Name NFC-V copy" : "Name new UID copy");
    text_input_set_result_callback(
        app->text_input,
        nfc_protocol_support_common_text_input_done_callback,
        app,
        app->text_store,
        NFC_NAME_SIZE,
        true);
    ValidatorIsFile* validator =
        validator_is_file_alloc_init(NFC_APP_FOLDER, NFC_APP_EXTENSION, NULL);
    text_input_set_validator(app->text_input, validator_is_file_callback, validator);
    view_dispatcher_switch_to_view(app->view_dispatcher, NfcViewTextInput);
}

static bool nfc_uid_copy_confirm_generic(NfcApp* app) {
    DialogMessage* message = dialog_message_alloc();
    dialog_message_set_header(message, "Save as NFC-V?", 64, 1, AlignCenter, AlignTop);
    dialog_message_set_text(
        message,
        "Keep memory layout.\nOmit SLIX-only fields.\nOriginal stays saved.",
        64,
        15,
        AlignCenter,
        AlignTop);
    dialog_message_set_buttons(message, "Back", NULL, "Copy");
    bool accepted = dialog_message_show(app->dialogs, message) == DialogMessageButtonRight;
    dialog_message_free(message);
    return accepted;
}

static bool nfc_uid_copy_save(NfcApp* app, NfcProtocol protocol) {
    FuriString* path = furi_string_alloc_printf(
        "%s/%s%s", NFC_APP_FOLDER, app->text_store, NFC_APP_SHADOW_EXTENSION);
    bool available = storage_common_stat(app->storage, furi_string_get_cstr(path), NULL) ==
                     FSE_NOT_EXIST;
    furi_string_printf(path, "%s/%s%s", NFC_APP_FOLDER, app->text_store, NFC_APP_EXTENSION);
    // nfc_device_save opens its path for replacement. Reserve a new file first.
    File* reservation = storage_file_alloc(app->storage);
    available =
        available &&
        storage_file_open(reservation, furi_string_get_cstr(path), FSAM_WRITE, FSOM_CREATE_NEW);
    storage_file_free(reservation);
    bool saved = false;
    if(available) {
        NfcDevice* copy = nfc_device_alloc();
        nfc_device_set_data(copy, protocol, nfc_device_get_data(app->nfc_device, protocol));
        saved = nfc_device_set_uid(copy, app->byte_input_store, ISO15693_3_UID_SIZE) &&
                nfc_device_save(copy, furi_string_get_cstr(path));
        if(saved) {
            NfcDevice* check = nfc_device_alloc();
            saved = nfc_device_load(check, furi_string_get_cstr(path)) &&
                    nfc_device_is_equal(copy, check);
            if(saved) {
                const Iso15693_3Data* want = nfc_device_get_data(copy, NfcProtocolIso15693_3);
                const Iso15693_3Data* got = nfc_device_get_data(check, NfcProtocolIso15693_3);
                saved = want->read_state == got->read_state &&
                        want->security_complete == got->security_complete;
            }
            if(saved) {
                nfc_device_set_data(
                    app->nfc_device, protocol, nfc_device_get_data(check, protocol));
                furi_string_set(app->file_path, path);
                furi_string_set(app->file_name, app->text_store);
            }
            nfc_device_free(check);
        }
        nfc_device_free(copy);
        if(!saved) storage_common_remove(app->storage, furi_string_get_cstr(path));
    }
    furi_string_free(path);
    return saved;
}

bool nfc_scene_uid_copy_on_event(void* context, SceneManagerEvent event) {
    NfcApp* app = context;
    if(event.type != SceneManagerEventTypeCustom || event.event != NfcCustomEventTextInputDone)
        return false;
    NfcProtocol protocol = nfc_device_get_protocol(app->nfc_device);
    if(nfc_uid_copy_generic(app)) {
        if(!nfc_uid_copy_confirm_generic(app)) return true;
        protocol = NfcProtocolIso15693_3;
    }
    if(nfc_uid_copy_save(app, protocol)) {
        notification_message(app->notifications, &sequence_success);
        scene_manager_search_and_switch_to_previous_scene(app->scene_manager, NfcSceneSavedMenu);
    } else {
        dialog_message_show_storage_error(app->dialogs, "Can't verify copy.\nTry a new name.");
    }
    return true;
}

void nfc_scene_uid_copy_on_exit(void* context) {
    NfcApp* app = context;
    void* validator = text_input_get_validator_callback_context(app->text_input);
    text_input_set_validator(app->text_input, NULL, NULL);
    validator_is_file_free(validator);
    text_input_reset(app->text_input);
    memset(app->byte_input_store, 0, sizeof(app->byte_input_store));
}
