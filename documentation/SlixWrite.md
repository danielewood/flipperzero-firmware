# ICODE SLIX user memory writing

This experimental NFC app feature transfers a complete user image to one **base ICODE SLIX** tag with 28 four-byte blocks (112 bytes). A destination may have a different UID. The writer preserves that UID and leaves AFI, DSFID, lock bits, passwords, privacy, EAS and counters alone. It has no generic block editor or lock operation.

Only use an expendable destination whose contents you can replace. Writes are independent. Removing a tag or cancelling mid-transfer can leave a partially updated image. A full memory read never proves a tag can be programmed.

## Using the app

1. Read a source and open **More → Write user data**, or open **Saved → [file] → Write user data**. A known partial read or unsupported profile hides this action. For a trusted older file without read history, the confirmation screen warns that the source could be incomplete. Prefer a new capture.
2. Remove the source and present just one destination. Wait for its UID and changed-block count. **Cancel** leaves the tag untouched. An exact match reports **Already matches**.
3. Check the destination UID and count. Choose **Write data** and keep the tag in place through rechecking, programming and verification. A change to the UID, data or permissions invalidates the preview.
4. Back stops after any in-flight exchange. On a failure, note the block, verified count and any tag error. **Retry** starts a new scan and requires a new confirmation for remaining changes. A verified count alone cannot establish that the full image matches.

The profile excludes SLIX-S, SLIX-L, SLIX2 and other geometries. Identify unfamiliar tags read-only. A listing for 256 bytes alone cannot establish chip type, memory layout or support. Never truncate or pad an image to fit.

## UID safety

**Write user data** addresses the destination by its current UID. Only the 28 user blocks can be programmed. If two images differ only in UID, the result is **Already matches** with zero writes. Neither a retry nor a successful transfer can start a UID operation.

**Edit saved UID** changes an ISO 15693 file on the SD card. **NFC-V check vanity** only reads the tag. Neither operation can program a physical UID.

Physical UID programming is unavailable. Any future implementation must have its own explicit menu action, a separate operation and a fresh confirmation showing both current and requested UIDs. Never add a UID option to **Write user data**, infer a UID change from a saved file, reuse a data-write confirmation or chain these operations. Cancel, Back, retry and tag replacement must discard any pending UID authorization.

## Custom NFC-V identifiers and 256-byte tags

The two tools in **NFC → Add Manually** work independently of the SLIX writer.

- **NFC-V 256 B (virtual)** creates a fresh blank ISO 15693 image with 64 four-byte blocks. Enter seven bytes after the required `E0` prefix, choose a name, then select the file under Saved to emulate it. Each file has its own UID. The [sample](../applications/debug/unit_tests/host/slix/Vanity256.nfc) is a test fixture. The editor starts cleared.
- **NFC-V check vanity** accepts all seven bytes after `E0` (14 hex digits) for one tag at a time. Present a blank 64 × 4 tag. A complete data read and 64 zero lock bytes are required. Compare the current and proposed UIDs. Retry rescans, Edit changes the suffix, and Virtual opens a new emulation image with the proposed UID.

Both editors keep only the ISO 15693 prefix `E0` fixed. For example, enter `42 DE AD BE EF CA FE` to produce `E0 42 DE AD BE EF CA FE`. The six bytes `DE AD BE EF CA FE` leave room for one more byte of your choice. Leading zeros are significant.

The [NXP UID layout](https://www.nxp.com/docs/en/data-sheet/SL2S2002_SL2S2102.pdf#page=12) assigns the second byte `04` to NXP. In `E0 04 01 …`, the third byte `01` and product bits in the fourth byte help [Flipper classify the tag](../lib/nfc/protocols/slix/slix.c). Choosing other values can change reader identification. A generic virtual image still has 64 four-byte blocks, regardless of the UID.

The live **SLIX prefix** indicator uses Flipper's base SLIX detector. The first three bytes must be `E0 04 01` and the fourth must satisfy `(byte & 0x18) == 0x10`. Written in binary that byte is `xxx10xxx`. Six bits in it and all 32 bits of the final four bytes are free. For a simple example, `E0 04 01 10 BE EF CA FE` passes this prefix check. The indicator leaves all seven input bytes editable. It makes no claim about the chip, available commands or user memory size.

**Both tools leave physical UIDs untouched.** A lock map describes user blocks only. A writable UID is a vendor extension, and a standard [NXP SLIX](https://www.nxp.com/docs/en/data-sheet/SL2S2002_SL2S2102.pdf#page=12) has a factory-set UID. The [Proxmark3 compatibility notes](https://github.com/RfidResearchGroup/proxmark3/blob/86468b9f136df5e501775a64c4fe9350a60c324c/doc/magic_cards_notes.md#iso15693-magic) record a 64-block Gen2 sample and warn that capacity cannot establish generation. Before adding a physical profile, confirm the exact hardware and command family, check how it acknowledges programming, and verify UID persistence after a field reset. Use an isolated expendable sample and check that user data, lock status and metadata remain unchanged.

## Transfer and failure handling

- [Read tracking](../lib/nfc/protocols/iso15693_3/iso15693_3_poller_i.c) records data and status success separately, before optional-command failures are filtered. Zero bytes can represent a valid blank image. The [file format](file_formats/NfcFileFormats.md#iso15693-3-and-slix-user-memory) keeps the distinction across saves.
- The [writer](../lib/nfc/protocols/slix/slix_writer.c) copies the source. The [app](../applications/main/nfc/helpers/protocol_support/slix/slix_write.c) runs it via `nfc_poller_start_ex` on a SLIX poller. This uses ISO 15693 parent events and skips the ordinary SLIX password flow. Normal activation can issue unaddressed discovery reads. The writer bases its decisions on new addressed responses.
- Each scan reads system information (`2B`), all 28 single blocks (`20`) and 28 security bytes (`2C 00 1B`). The response UID must match inventory. Only lock values 00 and 01 are accepted. One changed locked block rejects the entire operation. An unchanged locked block is skipped.
- The app stops the first poller at preview. Confirmation starts a new activation and repeats the scan. The [planner](../lib/nfc/protocols/slix/slix_write_plan.c) compares the full before and desired images, lock map, UID and change mask. It never uses saved lock bytes for authorization.
- Each changed block gets one addressed `21`, in ascending order. Flags are `22`. The request uses the destination UID in wire order, a zero-based index and four data bytes. The ISO layer adds and checks CRC. The only positive response body is `00`. Explicit errors preserve their code. The provisional write wait is 298,320 carrier cycles (22 ms), with the existing 4,202-cycle wait for reads.
- After an ACK or timeout the next request reads the same block. A lost ACK can count as success only if the data matches. There is no automatic resend. CRC errors, malformed responses, tag errors or unsuccessful verification stop the job. A final independent pass compares all 112 bytes including unchanged blocks.

## Reproducing the checks

Initialize the pinned submodules. Run from the firmware root with Python 3 and host Clang with AddressSanitizer and UndefinedBehaviorSanitizer.

```sh
git submodule update --init --recursive
python3 applications/debug/unit_tests/host/slix/run.py
```

The [host suite](../applications/debug/unit_tests/host/slix/) runs planner tests, the real file and stream code against synthetic saves, and a simulated transceiver below the production poller. It checks the frame and CRC, timeout selection, lost ACKs, changed destinations, locked blocks, interrupted writes, all 28 writes and zero writes on repeat. It substitutes the OS and hardware. It cannot measure RF timing, test the GUI or confirm EEPROM retention.

Build the two packages separately. Use each package with its own resources and apps.

| Build | Command | Purpose |
| --- | --- | --- |
| Normal firmware | `./fbt COMPACT=1 DEBUG=0 updater_package` | NFC app and real radio |
| Unit-test firmware | `./fbt FIRMWARE_APP_SET=unit_tests updater_package` | Mock NFC transport and [paired poller/listener tests](../applications/debug/unit_tests/tests/nfc/slix_write_test.c) |

On the matching test installation run `unit_tests test_nfc` from the CLI. See [Unit tests](UnitTests.md). A successful cross-build only checks compilation and packaging.

## Hardware validation still required

1. Check the app menus, UID preview, legacy warning, cancellation and retry on the device. Use an emulated disposable image first. If the emulator lacks the required addressed commands, record that gap and keep the checks in place.
2. Use a known expendable base SLIX destination. Save an independent baseline including metadata and lock status. Change just block 12 in a synthetic source. With a second reader recording passively, check for one addressed write, readback of block 12 and a complete final read. Record time from request end to ACK start.
3. Remove the field and independently reread. Check all 112 bytes, identity, metadata and lock map. Repeat the transfer and check for zero write requests.
4. Test cancellation, tag swaps and a late locked conflict on prepared test targets. Avoid creating permanent locks for testing. Record chip identification, firmware revision, timing, first uncertain block and verification counts. Redact identifiers before sharing traces.
