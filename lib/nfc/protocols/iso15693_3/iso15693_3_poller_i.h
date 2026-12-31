#pragma once

#include "iso15693_3_poller.h"

#include "iso15693_3_i.h"

#include <toolbox/bit_buffer.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ISO15693_3_POLLER_MAX_BUFFER_SIZE (64U)
// Initial EEPROM wait budget, 22 ms in 13.56 MHz carrier cycles.
#define ISO15693_3_POLLER_WRITE_FWT_FC    (298320U)

typedef enum {
    Iso15693_3PollerStateIdle,
    Iso15693_3PollerStateColResInProgress,
    Iso15693_3PollerStateColResFailed,
    Iso15693_3PollerStateActivated,
} Iso15693_3PollerState;

struct Iso15693_3Poller {
    Nfc* nfc;
    Iso15693_3PollerState state;
    Iso15693_3Data* data;
    BitBuffer* tx_buffer;
    BitBuffer* rx_buffer;

    NfcGenericEvent general_event;
    Iso15693_3PollerEvent iso15693_3_event;
    Iso15693_3PollerEventData iso15693_3_event_data;
    NfcGenericCallback callback;
    void* context;
};

const Iso15693_3Data* iso15693_3_poller_get_data(Iso15693_3Poller* instance);

/* Addressed operations use the target UID in display order. Block operations
 * require geometry from the same target. Call only from the poller callback. */
Iso15693_3Error iso15693_3_poller_get_system_info_addressed(
    Iso15693_3Poller* instance,
    const Iso15693_3Data* target,
    Iso15693_3SystemInfo* info);

Iso15693_3Error iso15693_3_poller_read_block_addressed(
    Iso15693_3Poller* instance,
    const Iso15693_3Data* target,
    uint16_t index,
    uint8_t* data,
    size_t size);

/** Read up to 32 security bytes starting at block zero. */
Iso15693_3Error iso15693_3_poller_get_blocks_security_addressed(
    Iso15693_3Poller* instance,
    const Iso15693_3Data* target,
    uint8_t* status,
    size_t count);

/** Writes one block. A successful reply still requires independent readback.
 * tag_error is zero unless a well-formed tag error was received. */
Iso15693_3Error iso15693_3_poller_write_block_addressed(
    Iso15693_3Poller* instance,
    const Iso15693_3Data* target,
    uint16_t index,
    const uint8_t* data,
    size_t size,
    uint8_t* tag_error);

#ifdef __cplusplus
}
#endif
