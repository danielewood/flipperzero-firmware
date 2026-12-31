#include "slix_write.h"

#include <nfc/protocols/slix/slix_poller.h>
#include <stdatomic.h>

struct NfcSlixWrite {
    SlixWriter* writer;
    bool confirmed;
    atomic_bool cancel;
    // Only the NFC worker updates these while polling. Join it before rendering a result.
    bool write_attempted;
    SlixWriteStatus status;
    SlixWriteProgress progress;
};

static NfcCommand nfc_slix_write_callback(NfcGenericEventEx event, void* context) {
    NfcApp* instance = context;
    struct NfcSlixWrite* job = instance->slix_write;
    if(atomic_load(&job->cancel)) return NfcCommandStop;

    const SlixWriteStatus previous = job->status;
    if(previous == SlixWriteWriting) job->write_attempted = true;
    job->status =
        slix_writer_step(job->writer, event.poller, event.parent_event_data, &job->progress);
    switch(job->status) {
    case SlixWriteSearching:
    case SlixWriteScanning:
        return NfcCommandContinue;
    case SlixWriteWriting:
    case SlixWriteVerifying:
        if(job->status != previous) {
            view_dispatcher_send_custom_event(
                instance->view_dispatcher,
                job->status == SlixWriteWriting ? NfcCustomEventSlixWriting :
                                                  NfcCustomEventSlixVerifying);
        }
        return NfcCommandContinue;
    default:
        view_dispatcher_send_custom_event(instance->view_dispatcher, NfcCustomEventSlixWriteDone);
        return NfcCommandStop;
    }
}

static void nfc_slix_write_busy(NfcApp* instance, const char* title) {
    Popup* popup = instance->popup;
    popup_reset(popup);
    popup_set_header(popup, title, 64, 8, AlignCenter, AlignTop);
    popup_set_text(
        popup,
        instance->slix_write->confirmed ? "Hold the tag still.\nBack to stop." :
                                          "Hold one spare SLIX tag\nto the back of Flipper.",
        64,
        27,
        AlignCenter,
        AlignTop);
    view_dispatcher_switch_to_view(instance->view_dispatcher, NfcViewPopup);
}

static void nfc_slix_write_start(NfcApp* instance) {
    widget_reset(instance->widget);
    nfc_slix_write_busy(
        instance, instance->slix_write->confirmed ? "Rechecking tag" : "Scan target");
    nfc_blink_read_start(instance);
    instance->poller = nfc_poller_alloc(instance->nfc, NfcProtocolSlix);
    nfc_poller_start_ex(instance->poller, nfc_slix_write_callback, instance);
}

static void nfc_slix_write_button(GuiButtonType button, InputType type, void* context) {
    if(type != InputTypeShort) return;
    NfcApp* instance = context;
    uint32_t event = NfcCustomEventViewExit;
    if(button == GuiButtonTypeRight) event = NfcCustomEventSlixWriteConfirm;
    if(button == GuiButtonTypeCenter) event = NfcCustomEventRetry;
    view_dispatcher_send_custom_event(instance->view_dispatcher, event);
}

static void
    nfc_slix_write_show(NfcApp* instance, const char* title, const char* text, bool retry) {
    Widget* widget = instance->widget;
    widget_reset(widget);
    widget_add_string_element(widget, 64, 2, AlignCenter, AlignTop, FontPrimary, title);
    widget_add_string_multiline_element(
        widget, 64, 15, AlignCenter, AlignTop, FontSecondary, text);
    const bool preview = instance->slix_write->status == SlixWritePreview;
    widget_add_button_element(
        widget, GuiButtonTypeLeft, preview ? "Cancel" : "Back", nfc_slix_write_button, instance);
    if(preview) {
        widget_add_button_element(
            widget, GuiButtonTypeRight, "Write", nfc_slix_write_button, instance);
    } else if(retry) {
        widget_add_button_element(
            widget, GuiButtonTypeCenter, "Retry", nfc_slix_write_button, instance);
    }
    view_dispatcher_switch_to_view(instance->view_dispatcher, NfcViewWidget);
}

static void nfc_slix_write_preview(NfcApp* instance) {
    const SlixWriteProgress* progress = &instance->slix_write->progress;
    FuriString* text = instance->text_box_store;
    furi_string_set(text, "UID ");
    for(size_t i = 0; i < sizeof(progress->uid); ++i) {
        furi_string_cat_printf(text, "%02X", progress->uid[i]);
    }
    furi_string_cat(
        text,
        progress->legacy ? "\nNo read history. Data\nmay be incomplete!" :
                           "\nReplace user data only.\nUID stays the same.");
    nfc_text_store_set(
        instance, "Write %u block%s?", progress->total, progress->total == 1 ? "" : "s");
    nfc_slix_write_show(instance, instance->text_store, furi_string_get_cstr(text), false);
}

static void nfc_slix_write_result(NfcApp* instance) {
    const struct NfcSlixWrite* job = instance->slix_write;
    const SlixWriteProgress* progress = &job->progress;
    const char* title;
    switch(job->status) {
    case SlixWritePreview:
        nfc_slix_write_preview(instance);
        return;
    case SlixWriteIdentical:
        nfc_slix_write_show(instance, "Already matches", "No blocks written.", false);
        return;
    case SlixWriteSuccess:
        dolphin_deed(DolphinDeedNfcSave);
        notification_message(instance->notifications, &sequence_success);
        nfc_text_store_set(
            instance,
            "%u block%s written.\nAll user data verified.",
            progress->verified,
            progress->verified == 1 ? "" : "s");
        nfc_slix_write_show(instance, "Write complete", instance->text_store, false);
        return;
    case SlixWriteWrongTag:
        title = "Wrong tag";
        break;
    case SlixWriteChanged:
        title = "Target changed";
        break;
    case SlixWriteLocked:
        title = "Block locked";
        break;
    case SlixWriteReadFailed:
        title = "Read failed";
        break;
    case SlixWriteFailed:
        title = "Write failed";
        break;
    case SlixWriteVerifyFailed:
        title = "Verify failed";
        break;
    default:
        // Back interrupted a running stage. Already programmed blocks may remain.
        title = "Stopped";
        break;
    }

    FuriString* text = instance->text_box_store;
    furi_string_reset(text);
    if(progress->block != UINT8_MAX) {
        furi_string_cat_printf(text, "Block %u\n", progress->block);
    }
    if(progress->tag_error) {
        furi_string_cat_printf(text, "Tag error 0x%02X\n", progress->tag_error);
    } else if(job->write_attempted) {
        furi_string_cat(
            text,
            progress->verified == progress->total ? "Final check incomplete.\n" :
                                                    "Data may be partial.\n");
    }
    if(job->write_attempted) {
        furi_string_cat_printf(text, "%u/%u writes verified", progress->verified, progress->total);
    } else {
        furi_string_cat(text, "No blocks written.");
    }
    if(!atomic_load(&job->cancel)) notification_message(instance->notifications, &sequence_error);
    nfc_slix_write_show(instance, title, furi_string_get_cstr(text), true);
}

void nfc_scene_write_on_enter_slix(NfcApp* instance) {
    const SlixData* source = nfc_device_get_data(instance->nfc_device, NfcProtocolSlix);
    struct NfcSlixWrite* job = calloc(1, sizeof(struct NfcSlixWrite));
    instance->slix_write = job;
    instance->poller = NULL;
    atomic_init(&job->cancel, false);
    job->writer = slix_writer_alloc(source);
    if(job->writer) {
        nfc_slix_write_start(instance);
    } else {
        nfc_slix_write_show(instance, "Invalid source", "Read the SLIX tag again.", false);
    }
}

void nfc_scene_write_on_exit_slix(NfcApp* instance) {
    struct NfcSlixWrite* job = instance->slix_write;
    if(job->writer) slix_writer_free(job->writer);
    free(job);
    instance->slix_write = NULL;
}

bool nfc_scene_write_on_event_slix(NfcApp* instance, SceneManagerEvent event) {
    struct NfcSlixWrite* job = instance->slix_write;
    if(instance->poller) {
        if(event.type == SceneManagerEventTypeBack) {
            if(!job->confirmed) return false;
            // Suppress the next write callback. An in-flight transaction may still finish.
            atomic_store(&job->cancel, true);
        } else if(event.type == SceneManagerEventTypeCustom) {
            if(event.event == NfcCustomEventSlixWriting) {
                nfc_slix_write_busy(instance, "Writing");
                return true;
            } else if(event.event == NfcCustomEventSlixVerifying) {
                nfc_slix_write_busy(instance, "Verifying");
                return true;
            } else if(event.event != NfcCustomEventSlixWriteDone) {
                return false;
            }
        } else {
            return false;
        }
        nfc_poller_stop(instance->poller);
        nfc_poller_free(instance->poller);
        instance->poller = NULL;
        nfc_blink_stop(instance);
        nfc_slix_write_result(instance);
        return true;
    }

    if(event.type != SceneManagerEventTypeCustom) return false;
    if(event.event == NfcCustomEventViewExit) {
        scene_manager_previous_scene(instance->scene_manager);
    } else if(event.event == NfcCustomEventSlixWriteConfirm && job->status == SlixWritePreview) {
        slix_writer_confirm(job->writer);
        job->confirmed = true;
        job->status = SlixWriteSearching;
        nfc_slix_write_start(instance);
    } else if(event.event == NfcCustomEventRetry && job->status != SlixWritePreview) {
        nfc_scene_write_on_exit_slix(instance);
        nfc_scene_write_on_enter_slix(instance);
    } else {
        return false;
    }
    return true;
}
