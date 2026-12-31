#include "../nfc_app_i.h"
#include "../helpers/protocol_support/iso15693_3/nfc_v_template.h"
#include "../helpers/protocol_support/nfc_protocol_support_gui_common.h"
#include "../helpers/protocol_support/iso15693_3/nfc_v_uid.h"

typedef enum {
    UidPanelScanning,
    UidPanelEvidence,
    UidPanelDetails,
    UidPanelSelect,
    UidPanelConfirm,
    UidPanelWorking,
    UidPanelResult,
} UidPanel;

typedef struct NfcUidScene {
    NfcVUidJob* job; // Always NULL for Extra Actions -> Identify NFC-V tag.
    UidPanel panel;
    NfcVUidHint hint;
    NfcVUidHint selected;
    NfcVTrace* trace;
    bool slix;
    uint8_t target[ISO15693_3_UID_SIZE];
    uint16_t blocks;
    uint8_t width;
    bool held;
} NfcUidScene;

static NfcCommand nfc_uid_read(NfcGenericEvent event, void* context) {
    NfcApp* app = context;
    NfcUidScene* scene = app->uid_scene;
    const Iso15693_3PollerEvent* activation = event.event_data;
    const Iso15693_3Data* live = NULL;
    if(activation->type == Iso15693_3PollerEventTypeReady) {
        live = nfc_poller_get_data(app->poller);
    } else if(
        scene->panel == UidPanelScanning &&
        (activation->data->error == Iso15693_3ErrorTimeout ||
         activation->data->error == Iso15693_3ErrorNotPresent)) {
        // Discovery alone waits for a target. Loss after consent ends this job.
        return NfcCommandContinue;
    }

    if(scene->panel == UidPanelScanning && live) {
        scene->hint = nfc_v_uid_hint(live);
        scene->blocks = live->system_info.block_count;
        scene->width = live->system_info.block_size;
        memcpy(scene->target, live->uid, sizeof(scene->target));
        scene->slix = nfc_v_uid_has_slix_prefix(live->uid);
        nfc_v_trace_detection(
            scene->trace, scene->blocks, scene->width, nfc_v_uid_evidence(scene->hint));
    }
    if(scene->job) nfc_v_uid_process(scene->job, event.instance, live);
    view_dispatcher_send_custom_event(app->view_dispatcher, NfcCustomEventUidRead);
    return NfcCommandStop;
}

static void nfc_uid_poll(NfcApp* app, UidPanel panel, const char* title) {
    app->uid_scene->panel = panel;
    widget_reset(app->widget);
    popup_reset(app->popup);
    popup_set_header(app->popup, title, 64, 6, AlignCenter, AlignTop);
    popup_set_text(
        app->popup, "One isolated tag only.\nKeep it still.", 64, 25, AlignCenter, AlignTop);
    view_dispatcher_switch_to_view(app->view_dispatcher, NfcViewPopup);
    nfc_blink_read_start(app);
    app->poller = nfc_poller_alloc(app->nfc, NfcProtocolIso15693_3);
    nfc_poller_start(app->poller, nfc_uid_read, app);
}

static void nfc_uid_stop(NfcApp* app) {
    nfc_poller_stop(app->poller);
    nfc_poller_free(app->poller);
    app->poller = NULL;
    nfc_blink_stop(app);
    popup_reset(app->popup);
}

static void nfc_uid_button(GuiButtonType button, InputType type, void* context) {
    NfcApp* app = context;
    NfcUidScene* scene = app->uid_scene;
    if(button == GuiButtonTypeRight && type == InputTypeShort) {
        if(scene->panel == UidPanelEvidence)
            view_dispatcher_send_custom_event(app->view_dispatcher, NfcCustomEventUidDetails);
        if(scene->panel == UidPanelDetails)
            view_dispatcher_send_custom_event(app->view_dispatcher, NfcCustomEventUidSelect);
    } else if(button == GuiButtonTypeCenter && scene->panel == UidPanelConfirm) {
        // A long press begun on a prior screen cannot authorize this screen.
        if(type == InputTypeLong && scene->held) {
            view_dispatcher_send_custom_event(app->view_dispatcher, NfcCustomEventUidHold);
        }
        scene->held = type == InputTypePress;
    } else if(button == GuiButtonTypeLeft && type == InputTypeShort) {
        view_dispatcher_send_custom_event(app->view_dispatcher, NfcCustomEventViewExit);
    }
}

static void nfc_uid_view(NfcApp* app, UidPanel panel, const char* title, const char* text) {
    NfcUidScene* scene = app->uid_scene;
    scene->panel = panel;
    scene->held = false;
    widget_reset(app->widget);
    widget_add_string_element(app->widget, 64, 1, AlignCenter, AlignTop, FontPrimary, title);
    widget_add_string_multiline_element(
        app->widget, 64, 14, AlignCenter, AlignTop, FontSecondary, text);
    if(panel == UidPanelConfirm) {
        widget_add_button_element(
            app->widget, GuiButtonTypeCenter, "Hold OK to write", nfc_uid_button, app);
    } else {
        widget_add_button_element(app->widget, GuiButtonTypeLeft, "Back", nfc_uid_button, app);
        if(panel == UidPanelEvidence || panel == UidPanelDetails) {
            widget_add_button_element(
                app->widget,
                GuiButtonTypeRight,
                panel == UidPanelEvidence ? "Details" : "Select",
                nfc_uid_button,
                app);
        }
    }
    view_dispatcher_switch_to_view(app->view_dispatcher, NfcViewWidget);
}

static void nfc_uid_trace_finish(NfcApp* app, const char* result) {
    NfcUidScene* scene = app->uid_scene;
    if(!scene->trace) return;
    if(!nfc_v_trace_finish(
           scene->trace, app->storage, scene->job ? "uid" : "identify", result, 0)) {
        app->nfc_v_logging = false;
        app->nfc_v_log_failed = true;
    }
    scene->trace = NULL;
    if(scene->job) nfc_v_uid_set_trace(scene->job, NULL);
}

static void nfc_uid_evidence(NfcApp* app) {
    NfcUidScene* scene = app->uid_scene;
    FuriString* text = app->text_box_store;
    NfcVGuard guard = nfc_v_guard_check(app->storage, scene->target);
    const bool blocked = guard != NfcVGuardClear;
    const char* title = !scene->blocks                ? "Unknown tag" :
                        guard == NfcVGuardProtected   ? "Tag protected" :
                        guard == NfcVGuardUnavailable ? "Check SD card" :
                        scene->job                    ? "UID write check" :
                                                        "NFC-V read only";
    const char* action = blocked    ? "Writes blocked." :
                         scene->job ? "UID write unverified" :
                                      "Read only.";
    furi_string_printf(
        text,
        "%s %u x %u\n%s\n%s",
        scene->slix ? "SLIX prefix" : "NFC-V",
        scene->blocks,
        scene->width,
        nfc_v_uid_evidence(scene->hint),
        action);
    bool review = scene->job && !blocked && nfc_v_uid_status(scene->job) == NfcVUidReview;
    if(!review)
        nfc_uid_trace_finish(
            app,
            !scene->blocks              ? "incomplete" :
            guard == NfcVGuardProtected ? "protected" :
            blocked                     ? "guard-error" :
                                          "read-only");
    nfc_uid_view(
        app, review ? UidPanelEvidence : UidPanelResult, title, furi_string_get_cstr(text));
}

static void nfc_uid_details(NfcApp* app) {
    NfcUidScene* scene = app->uid_scene;
    furi_string_printf(
        app->text_box_store,
        "File %.17s\n%s\nUnsure? Go back.",
        furi_string_get_cstr(app->file_name),
        scene->hint == NfcVUidGen3 ? "Check tag model first." : "May be a regular tag.");
    nfc_uid_view(
        app, UidPanelDetails, "Know the type?", furi_string_get_cstr(app->text_box_store));
}

static void nfc_uid_select(NfcApp* app) {
    app->uid_scene->panel = UidPanelSelect;
    widget_reset(app->widget);
    submenu_reset(app->submenu);
    submenu_set_header(app->submenu, "Verified tag type?");
    submenu_add_item(
        app->submenu,
        "Back",
        NfcCustomEventViewExit,
        nfc_protocol_support_common_submenu_callback,
        app);
    submenu_add_item(
        app->submenu,
        "Gen1",
        NfcCustomEventUidGen1,
        nfc_protocol_support_common_submenu_callback,
        app);
    submenu_add_item(
        app->submenu,
        "Gen2",
        NfcCustomEventUidGen2,
        nfc_protocol_support_common_submenu_callback,
        app);
    submenu_add_item(
        app->submenu,
        "Gen3",
        NfcCustomEventUidGen3,
        nfc_protocol_support_common_submenu_callback,
        app);
    submenu_set_selected_item(app->submenu, NfcCustomEventViewExit);
    view_dispatcher_switch_to_view(app->view_dispatcher, NfcViewMenu);
}

static void nfc_uid_confirm_view(NfcApp* app) {
    NfcVUidJob* job = app->uid_scene->job;
    FuriString* text = app->text_box_store;
    const uint8_t* current = nfc_v_uid_before(job)->uid;
    const uint8_t* requested = nfc_v_uid_requested(job);
    furi_string_set(text, "Old ");
    for(size_t i = 0; i < ISO15693_3_UID_SIZE; i++)
        furi_string_cat_printf(text, "%02X", current[i]);
    furi_string_cat(text, "\nNew ");
    for(size_t i = 0; i < ISO15693_3_UID_SIZE; i++)
        furi_string_cat_printf(text, "%02X", requested[i]);
    furi_string_cat_printf(text, "\nGen%u. One tag only.", app->uid_scene->selected);
    nfc_uid_view(app, UidPanelConfirm, "Write UID only?", furi_string_get_cstr(text));
}

static void nfc_uid_finished(NfcApp* app) {
    NfcUidScene* scene = app->uid_scene;
    if(!scene->job || nfc_v_uid_status(scene->job) == NfcVUidReview ||
       (scene->panel == UidPanelScanning && scene->target[0] == 0xE0 &&
        nfc_v_guard_check(app->storage, scene->target) != NfcVGuardClear)) {
        nfc_uid_evidence(app);
        return;
    }

    const char* title = "No UID written";
    const char* message;
    switch(nfc_v_uid_status(scene->job)) {
    case NfcVUidVerify:
        // The previous poller has stopped. Verify using a new field and inventory.
        furi_delay_ms(30);
        nfc_uid_poll(app, UidPanelWorking, "Verifying UID");
        return;
    case NfcVUidProtected:
        title = "Tag protected";
        message = "UID write blocked.";
        break;
    case NfcVUidGuardError:
        title = "Check SD card";
        message = "UID write blocked.";
        break;
    case NfcVUidSuccess:
        title = "UID verified";
        message = "User data and locks\nunchanged.";
        notification_message(app->notifications, &sequence_success);
        break;
    case NfcVUidIdentical:
        message = "UID already matches.";
        break;
    case NfcVUidIncomplete:
        message = "Need a full read and\nblock lock status.";
        break;
    case NfcVUidUnsupported:
        message = "Unknown generation\nor unsupported layout.";
        break;
    case NfcVUidLocked:
        message = "Locked or unknown\nblock status.";
        break;
    case NfcVUidUnsafe:
        message = "Cannot confirm one\ncompatible tag.";
        break;
    case NfcVUidChanged:
        message = "Tag lost or changed.\nStart again.";
        break;
    case NfcVUidCancelled:
        message = "Cancelled.";
        break;
    case NfcVUidMismatch:
    case NfcVUidUncertain:
        title = "Check tag";
        message = "UID may be partial.\nRead the tag again.\nCheck data and locks.";
        notification_message(app->notifications, &sequence_error);
        break;
    default:
        message = "Start again.";
        break;
    }
    static const char* const results[] = {
        [NfcVUidIdentical] = "identical",
        [NfcVUidIncomplete] = "incomplete",
        [NfcVUidUnsupported] = "unsupported",
        [NfcVUidLocked] = "locked",
        [NfcVUidUnsafe] = "unsafe",
        [NfcVUidChanged] = "changed",
        [NfcVUidCancelled] = "cancelled",
        [NfcVUidUncertain] = "uncertain",
        [NfcVUidMismatch] = "verify-failed",
        [NfcVUidSuccess] = "success",
        [NfcVUidProtected] = "protected",
        [NfcVUidGuardError] = "guard-error"};
    NfcVUidStatus status = nfc_v_uid_status(scene->job);
    nfc_uid_trace_finish(
        app, status < COUNT_OF(results) && results[status] ? results[status] : "stopped");
    nfc_uid_view(app, UidPanelResult, title, message);
}

void nfc_scene_write_uid_on_enter(void* context) {
    NfcApp* app = context;
    NfcUidScene* scene = calloc(1, sizeof(NfcUidScene));
    app->uid_scene = scene;
    app->poller = NULL;
    bool write = scene_manager_get_scene_state(app->scene_manager, NfcSceneWriteUid) != 0;
    scene_manager_set_scene_state(app->scene_manager, NfcSceneWriteUid, 0);
    if(write) {
        size_t length;
        const uint8_t* uid = nfc_device_get_uid(app->nfc_device, &length);
        scene->job = nfc_v_uid_alloc(uid, length);
        if(!scene->job) {
            nfc_uid_view(
                app, UidPanelResult, "Invalid saved UID", "Expected 8 bytes\nstarting with E0.");
            return;
        }
    }
    scene->trace = nfc_v_trace_alloc(app->nfc_v_logging);
    if(scene->job) nfc_v_uid_set_trace(scene->job, scene->trace);
    nfc_uid_poll(app, UidPanelScanning, write ? "Scan UID target" : "Identify NFC-V");
}

bool nfc_scene_write_uid_on_event(void* context, SceneManagerEvent event) {
    NfcApp* app = context;
    NfcUidScene* scene = app->uid_scene;
    if(event.type == SceneManagerEventTypeBack) {
        if(scene->panel == UidPanelWorking) {
            nfc_v_uid_cancel(scene->job);
            return true;
        }
        return false;
    }
    if(event.type != SceneManagerEventTypeCustom) return false;
    if(event.event == NfcCustomEventUidRead && app->poller) {
        // Join before inspecting any worker-owned result.
        nfc_uid_stop(app);
        nfc_uid_finished(app);
    } else if(event.event == NfcCustomEventViewExit && !app->poller) {
        scene_manager_previous_scene(app->scene_manager);
    } else if(event.event == NfcCustomEventUidDetails && scene->panel == UidPanelEvidence) {
        nfc_uid_details(app);
    } else if(event.event == NfcCustomEventUidSelect && scene->panel == UidPanelDetails) {
        nfc_uid_select(app);
    } else if(
        scene->panel == UidPanelSelect && event.event >= NfcCustomEventUidGen1 &&
        event.event <= NfcCustomEventUidGen3) {
        scene->selected = (NfcVUidHint)(NfcVUidGen1 + event.event - NfcCustomEventUidGen1);
        submenu_reset(app->submenu);
        if(scene->selected != scene->hint) {
            nfc_uid_trace_finish(app, "profile-mismatch");
            nfc_uid_view(
                app, UidPanelResult, "Type mismatch", "Layout disagrees.\nNo writes sent.");
        } else {
            nfc_uid_confirm_view(app);
        }
    } else if(event.event == NfcCustomEventUidHold && scene->panel == UidPanelConfirm) {
        if(nfc_v_uid_confirm(scene->job, scene->selected, app->storage))
            nfc_uid_poll(app, UidPanelWorking, "Recheck / write UID");
        else
            nfc_uid_finished(app);
    }
    return true;
}

void nfc_scene_write_uid_on_exit(void* context) {
    NfcApp* app = context;
    NfcUidScene* scene = app->uid_scene;
    if(scene->job) nfc_v_uid_cancel(scene->job);
    if(app->poller) nfc_uid_stop(app);
    nfc_uid_trace_finish(app, "cancelled");
    submenu_reset(app->submenu);
    widget_reset(app->widget);
    furi_string_reset(app->text_box_store);
    nfc_v_uid_free(scene->job);
    free(scene);
    app->uid_scene = NULL;
}
