#pragma once

#include "slix.h"

#include <nfc/nfc_poller.h>
#include <nfc/protocols/iso15693_3/iso15693_3_poller.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief SlixPoller opaque type definition.
 */
typedef struct SlixPoller SlixPoller;

/** One user-memory transfer. Owns the source bytes and confirmation snapshot. */
typedef struct SlixWriter SlixWriter;

typedef enum {
    SlixWriteSearching,
    SlixWriteScanning,
    SlixWritePreview,
    SlixWriteWriting,
    SlixWriteVerifying,
    SlixWriteIdentical,
    SlixWriteSuccess,
    SlixWriteWrongTag,
    SlixWriteChanged,
    SlixWriteLocked,
    SlixWriteReadFailed,
    SlixWriteFailed,
    SlixWriteVerifyFailed,
} SlixWriteStatus;

typedef struct {
    uint8_t uid[ISO15693_3_UID_SIZE]; /**< Destination UID in display order. */
    uint8_t total; /**< Number of different blocks in the preview. */
    uint8_t verified; /**< Changed blocks verified by immediate readback. */
    uint8_t block; /**< Zero-based block index, or UINT8_MAX when inapplicable. */
    uint8_t tag_error; /**< Explicit ISO write error, or zero when unavailable. */
    bool legacy; /**< Warn that the source file lacks read history before confirming. */
} SlixWriteProgress;

/** Check whether this source can be offered for preview. */
bool slix_writer_is_supported(const SlixData* source);

/** Copy the source and start in read-only preview mode. Returns NULL for invalid sources. */
SlixWriter* slix_writer_alloc(const SlixData* source);

/** Free a transfer after stopping its poller. Retry requires a new transfer. */
void slix_writer_free(SlixWriter* writer);

/** Authorize only the previewed user blocks with the poller stopped.
 * A UID is an address here. Physical UID changes require an independent operation
 * and must never consume this confirmation, including on a retry.
 * Start a new SLIX poller with the same writer to revalidate before writing.
 * Calls outside SlixWritePreview have no effect.
 */
void slix_writer_confirm(SlixWriter* writer);

/** Advance once inside an nfc_poller_start_ex callback for NfcProtocolSlix.
 * Pass the poller and parent event from that callback. Continue polling only for
 * Searching, Scanning, Writing and Verifying. Stop on Preview or any final result.
 * The progress output is a copy and does not retain pointers to the poller.
 */
SlixWriteStatus slix_writer_step(
    SlixWriter* writer,
    SlixPoller* poller,
    const Iso15693_3PollerEvent* event,
    SlixWriteProgress* progress);

/** Metadata for one addressed exchange. Command zero means no frame was issued.
 * Contains no UID, user memory or credentials. */
typedef struct {
    uint8_t command;
    uint8_t block;
    Iso15693_3Error result;
} SlixWriteExchange;

/** Same operation as slix_writer_step, with optional per-command diagnostics. */
SlixWriteStatus slix_writer_step_ex(
    SlixWriter* writer,
    SlixPoller* poller,
    const Iso15693_3PollerEvent* event,
    SlixWriteProgress* progress,
    SlixWriteExchange* exchange);

/**
 * @brief Enumeration of possible Slix poller event types.
 */
typedef enum {
    SlixPollerEventTypeError, /**< An error occured while reading card. */
    SlixPollerEventTypePrivacyUnlockRequest, /**< Poller requests password to disable privacy mode. */
    SlixPollerEventTypeReady, /**< The card was successfully read by the poller. */
} SlixPollerEventType;

/**
 * @brief Slix poller privacy unlock context data.
 */
typedef struct {
    SlixPassword password; /**< Privacy password. */
    bool password_set; /**< Filed to indicate that password was set or not. */
} SlixPollerEventDataPrivacyUnlockContext;

/**
 * @brief Slixs poller event data.
 */
typedef union {
    SlixError error; /**< Error code indicating card reaing fail reason. */
    SlixPollerEventDataPrivacyUnlockContext privacy_password; /**< Privacy unlock event context. */
} SlixPollerEventData;

/**
 * @brief Slix poller event structure.
 *
 * Upon emission of an event, an instance of this struct will be passed to the callback.
 */
typedef struct {
    SlixPollerEventType type; /**< Type of emmitted event. */
    SlixPollerEventData* data; /**< Pointer to event specific data. */
} SlixPollerEvent;

/**
 * @brief Transmit and receive Slix frames in poller mode.
 *
 * Must ONLY be used inside the callback function.
 *
 * The rx_buffer will be filled with any data received as a response to data
 * sent from tx_buffer, with a timeout defined by the fwt parameter.
 *
 * @param[in, out] instance pointer to the instance to be used in the transaction.
 * @param[in] tx_buffer pointer to the buffer containing the data to be transmitted.
 * @param[out] rx_buffer pointer to the buffer to be filled with received data.
 * @param[in] fwt frame wait time (response timeout), in carrier cycles.
 * @return SlixErrorNone on success, an error code on failure.
 */
SlixError slix_poller_send_frame(
    SlixPoller* instance,
    const BitBuffer* tx_data,
    BitBuffer* rx_data,
    uint32_t fwt);

/**
 * @brief Send get nxp system info command and parse response.
 *
 * Must ONLY be used inside the callback function.
 *
 * @param[in, out] instance pointer to the instance to be used in the transaction.
 * @param[out] data pointer to the SlixSystemInfo structure to be filled.
 * @return SlixErrorNone on success, an error code on failure.
 */
SlixError slix_poller_get_nxp_system_info(SlixPoller* instance, SlixSystemInfo* data);

/**
 * @brief Read signature from card.
 *
 * Must ONLY be used inside the callback function.
 *
 * @param[in, out] instance pointer to the instance to be used in the transaction.
 * @param[out] data pointer to the SlixSignature structure to be filled.
 * @return SlixErrorNone on success, an error code on failure.
 */
SlixError slix_poller_read_signature(SlixPoller* instance, SlixSignature* data);

/**
 * @brief Get random number from card.
 *
 * Must ONLY be used inside the callback function.
 *
 * @param[in, out] instance pointer to the instance to be used in the transaction.
 * @param[out] data pointer to the SlixRandomNumber structure to be filled.
 * @return SlixErrorNone on success, an error code on failure.
 */
SlixError slix_poller_get_random_number(SlixPoller* instance, SlixRandomNumber* data);

/**
 * @brief Set password to card.
 *
 * Must ONLY be used inside the callback function.
 *
 * @param[in, out] instance pointer to the instance to be used in the transaction.
 * @param[in] type SlixPasswordType instance.
 * @param[in] password SlixPassword instance.
 * @param[in] random_number SlixRandomNumber instance.
 * @return SlixErrorNone on success, an error code on failure.
 */
SlixError slix_poller_set_password(
    SlixPoller* instance,
    SlixPasswordType type,
    SlixPassword password,
    SlixRandomNumber random_number);

#ifdef __cplusplus
}
#endif
