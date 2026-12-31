#include "nfc_v_trace.h"
#include <furi_hal_cortex.h>
#include <stdio.h>

// Data worst case: two scans (60), 28 writes, 28 readbacks, 28 final reads.
// UID worst case: two info checks, 57 masks, 4 guard reads, inventory, 4 writes and verification.
#define TRACE_LIMIT (128U * 1024U)
typedef struct {
    uint32_t elapsed_us;
    uint8_t command, index, result, tag_error;
} NfcVExchange;

struct NfcVTrace {
    NfcVExchange entries[152];
    const char* evidence;
    uint32_t start;
    uint16_t blocks;
    uint8_t width;
    uint8_t count;
    bool truncated;
};

NfcVTrace* nfc_v_trace_alloc(bool enabled) {
    if(!enabled) return NULL;
    NfcVTrace* trace = calloc(1, sizeof(NfcVTrace));
    trace->start = furi_get_tick();
    return trace;
}

uint32_t nfc_v_trace_start(const NfcVTrace* trace) {
    return trace ? furi_hal_cortex_timer_get(0).start : 0;
}

void nfc_v_trace_record(
    NfcVTrace* trace,
    uint32_t start,
    uint8_t command,
    uint8_t index,
    Iso15693_3Error result,
    uint8_t tag_error) {
    if(!trace || !command) return;
    uint32_t cycles = nfc_v_trace_start(trace) - start;
    if(trace->count >= COUNT_OF(trace->entries)) {
        trace->truncated = true;
        return;
    }
    trace->entries[trace->count++] = (NfcVExchange){
        cycles / furi_hal_cortex_instructions_per_microsecond(), command, index, result, tag_error};
}

void nfc_v_trace_detection(NfcVTrace* trace, uint16_t blocks, uint8_t width, const char* evidence) {
    if(!trace) return;
    trace->blocks = blocks;
    trace->width = width;
    trace->evidence = evidence;
}

static const char* nfc_v_trace_response(uint8_t result) {
    switch(result) {
    case Iso15693_3ErrorNone:
        return "ok";
    case Iso15693_3ErrorNotPresent:
        return "absent";
    case Iso15693_3ErrorWrongCrc:
        return "crc";
    case Iso15693_3ErrorTimeout:
        return "timeout";
    case Iso15693_3ErrorFormat:
        return "format";
    case Iso15693_3ErrorNotSupported:
        return "unsupported";
    case Iso15693_3ErrorUidMismatch:
        return "uid-mismatch";
    case Iso15693_3ErrorUnexpectedResponse:
        return "bad-reply";
    case Iso15693_3ErrorCustom:
        return "tag-error";
    default:
        return "error";
    }
}

bool nfc_v_trace_finish(
    NfcVTrace* trace,
    Storage* storage,
    const char* operation,
    const char* result,
    uint8_t verified) {
    if(!trace) return true;
    // File contains only fixed labels, command metadata and timing, never raw frames.
    File* file = storage_file_alloc(storage);
    FileInfo info;
    FS_Error stat = storage_common_stat(storage, NFC_V_TRACE_PATH, &info);
    bool rotate = stat == FSE_OK && info.size >= TRACE_LIMIT;
    bool ok = storage_file_open(
        file, NFC_V_TRACE_PATH, FSAM_WRITE, rotate ? FSOM_CREATE_ALWAYS : FSOM_OPEN_APPEND);
    if(ok) {
        char line[200];
        int n = snprintf(
            line,
            sizeof(line),
            "tick=%lu op=%s layout=%ux%u evidence=%s result=%s verified_blocks=%u frames=%u truncated=%u\n",
            (unsigned long)trace->start,
            operation,
            trace->blocks,
            trace->width,
            trace->evidence ? trace->evidence : "none",
            result,
            verified,
            trace->count,
            trace->truncated);
        ok = n > 0 && (size_t)n < sizeof(line) && storage_file_write(file, line, n) == (size_t)n;
        for(size_t i = 0; ok && i < trace->count; i++) {
            const NfcVExchange* e = &trace->entries[i];
            n = snprintf(
                line,
                sizeof(line),
                "cmd=%02X arg=%02X us=%lu response=%s/%u tag_err=%02X\n",
                e->command,
                e->index,
                (unsigned long)e->elapsed_us,
                nfc_v_trace_response(e->result),
                e->result,
                e->tag_error);
            ok = n > 0 && (size_t)n < sizeof(line) &&
                 storage_file_write(file, line, n) == (size_t)n;
        }
        ok = ok && storage_file_sync(file);
    }
    ok = storage_file_close(file) && ok;
    storage_file_free(file);
    free(trace);
    return ok;
}
