#pragma once

#include <storage/storage.h>
#include <nfc/protocols/iso15693_3/iso15693_3.h>

#define NFC_V_TRACE_PATH EXT_PATH("nfc/nfcv.log")

typedef struct NfcVTrace NfcVTrace;

// Optional, bounded. One trace per operation. Never touch storage in an RF callback.
NfcVTrace* nfc_v_trace_alloc(bool enabled);
uint32_t nfc_v_trace_start(const NfcVTrace* trace);
void nfc_v_trace_record(
    NfcVTrace* trace,
    uint32_t start,
    uint8_t command,
    uint8_t index,
    Iso15693_3Error result,
    uint8_t tag_error);
void nfc_v_trace_detection(NfcVTrace* trace, uint16_t blocks, uint8_t width, const char* evidence);
bool nfc_v_trace_finish(
    NfcVTrace* trace,
    Storage* storage,
    const char* operation,
    const char* result,
    uint8_t verified);
