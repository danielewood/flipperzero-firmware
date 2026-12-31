# ICODE SLIX user memory and separate NFC-V UID operations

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

**Edit saved UID** saves a new file with the radio off. **Identify NFC-V tag** and **NFC-V check vanity** are read-only. Only **Write UID** can start the experimental UID programmer. It takes eight bytes from the selected file and has its own poller, review and one-time confirmation. It never imports the file's user memory, locks or settings.

### Protect a tag locally

1. Choose **Read → More → Tag protection** or **Saved → [file] → Tag protection**. Check the eight-byte UID. If you edited a copy, use the original capture or read the tag again.
2. Choose **Protect**. The screen changes to **Tag protected** after the SD entry has been verified. Back returns without removing protection. Reading, saving, editing a copy and emulation remain available.
3. Removal requires a fresh long OK on that UID's **Tag protected** screen. The two write workflows have no override.

The [guard](../applications/main/nfc/helpers/protocol_support/iso15693_3/nfc_v_guard.c) checks the **live destination** before offering confirmation and again when accepting it. The writer then requires a fresh read matching that destination. A protected source can still supply data to a different target. An SD lookup error blocks both operations. If you see **Check SD card**, check the card and the tag's protection screen.

Protection applies to this NFC app on this SD card. Each UID has a private marker named `/ext/nfc/.protect-<16 uppercase hex digits>`. The filename contains the UID. Include hidden files in private backups. Even an empty marker blocks writes. Removal, replacement of the card or changing the tag's UID with an external reader can remove coverage. Tags sharing a UID share the rule. This feature cannot lock a chip or stop other apps, CLI commands or readers.

### Edit a saved file

1. Open **NFC → Saved → [ISO 15693 or SLIX file] → Edit saved UID**. Enter seven bytes after `E0`. The prefix indicator updates while you edit.
2. Choose a new name. The [copy scene](../applications/main/nfc/scenes/nfc_scene_uid_copy.c) checks for name and shadow conflicts, creates a new file in `/ext/nfc`, then reopens and compares it before switching to its menu. The original and any original shadow stay intact. Back cancels the current step.
3. A compatible SLIX UID keeps its subtype. A different subtype or a changed SLIX2 UID prompts **Save as NFC-V?** because the SLIX2 signature belongs to the original UID. A generic copy retains the ISO memory layout, data, status and read history and omits SLIX-specific fields. Decline to keep editing without saving.

### Identify a destination

Open **NFC → Extra Actions → Identify NFC-V tag**. This runs ordinary ISO 15693 discovery and reads. The [classifier](../applications/main/nfc/helpers/protocol_support/iso15693_3/nfc_v_uid.c) reports evidence from the live tag. A standard [NXP ICODE SLIX](https://www.nxp.com/docs/en/data-sheet/SL2S2002_SL2S2102.pdf#page=1) has a factory-set UID. Unlocked user blocks say nothing about UID programmability.

| Display | Observation on a complete read | Interpretation |
| --- | --- | --- |
| Gen1 size only (low) | 28, 40 or 56 blocks × 4 bytes | Ordinary tags can have the same size. |
| Gen2 size only (low) | 64 blocks × 4 bytes | A 256-byte listing alone cannot establish Gen2. |
| Gen3 marker (high) | 80 blocks × 4 bytes, the documented eight-byte pattern at blocks `14` and `15` (hex) and the matching current UID in `10` and `11` | Consistent with an unfinalized Gen3 sample. No guarantee of writability. |
| Unknown / unsupported | Incomplete memory, unsupported layout or conflicting marker | No programming path. |

The [Proxmark3 observations](https://github.com/RfidResearchGroup/proxmark3/blob/86468b9f136df5e501775a64c4fe9350a60c324c/doc/magic_cards_notes.md#iso15693-magic) give no reliable passive test for Gen1 or Gen2. The app never attempts a write to discover the generation. Confirm the command family independently for the exact product before using the next operation.

### Write UID on a known, expendable UID-changeable tag

**Experimental. No physical tag profile has been validated on this build.** Isolate one tag before starting. These programming frames are unaddressed. Identical UIDs, a silent tag or a tag brought into the field after the scan can defeat multi-tag checks. A partial write can leave an unexpected UID or make a tag unreadable.

1. Choose **Saved → [file] → Write UID**. Review the prefix, geometry and confidence. **UID write unverified** warns that the observations alone cannot establish programmability. A matching UID finishes with zero programming commands. Local protection, missing lock status, a locked block or a mismatched addressed system information response stops the operation.
2. Open **Details**. Verify the filename and the tag model independently. Choose **Select** only for a known model. The menu defaults to **Back**. Explicitly choose Gen1, Gen2 or Gen3. A mismatch ends the attempt. Compare **Old**, **New** and generation, then hold OK to authorize one attempt. A tap or a hold carried over from the previous screen cannot authorize it.
3. Keep the target still. The [scene](../applications/main/nfc/scenes/nfc_scene_write_uid.c) restarts the poller. The job checks identity, geometry, data, metadata and lock status again. It checks an inventory mask for the current UID, probes 56 disjoint masks for other `E0` UIDs and rechecks addressed system information and inventory. An incompatible mask response stops the attempt.
4. After programming, the app resets the field and reads the tag again. **UID verified** requires a matching new UID and unchanged memory, lock map and reported metadata, except for the two Gen3 UID registers. **Check tag** means the result may be partial. Inspect independently before doing anything else. Back stops further programming after any in-flight exchange. No automatic retry, fallback or rollback occurs.

There is no general unlock mode. The [Proxmark3 sequences](https://github.com/RfidResearchGroup/proxmark3/blob/86468b9f136df5e501775a64c4fe9350a60c324c/armsrc/iso15693.c#L3512-L3800) are confined to the confirmed job. Gen1 requires all four special addresses to be outside advertised memory and return an explicit block-unavailable error on read. It then sends two preparation writes and the UID pair. Gen2 uses its dedicated vendor command for preparation and the UID pair. Gen3 only changes the matching configuration pair. The app never finalizes or permanently locks a UID.

The provisional 22 ms wait and strict single-byte `00` acknowledgements may reject some tags, including previously prepared Gen1 units. A missing or malformed reply stops the sequence and leaves the result uncertain even if the UID appears to have changed.

## Optional NFC-V diagnostics

Open **Extra Actions → NFC-V log OFF → Enable**. Logging stops when you close the NFC app or select **NFC-V log ON → Stop**. It starts disabled on each launch. **NFC-V log failed** means the app disabled logging after a storage failure. Check the SD card before enabling it again. A log failure does not change the reported RF outcome.

The [logger](../applications/main/nfc/helpers/protocol_support/iso15693_3/nfc_v_trace.c) buffers one operation in RAM. It appends a summary and up to 152 exchange records to `/ext/nfc/nfcv.log` after the poller stops. At 128 KiB the next operation starts a fresh file. Copy out important traces before reaching that limit. The file excludes UIDs, names, raw frames, passwords and user bytes.

| Field | Meaning |
| --- | --- |
| `tick`, `op`, `layout`, `evidence` | Device tick at operation start, identification or writer type, observed geometry and classification where available. |
| `result`, `verified_blocks`, `frames`, `truncated` | Final outcome, verified user writes, number of recorded exchanges and buffer overflow flag. |
| `cmd`, `arg` | Hex opcode and block, register or inventory mask bit count. `FF` denotes no index for system information. |
| `us` | Approximate microseconds for the software exchange, including processing. Measure actual air timing with a second reader. |
| `response`, `tag_err` | Result label and [ISO error enum](../lib/nfc/protocols/iso15693_3/iso15693_3.h), plus the explicit tag error in hex when available. |

Identification records a summary. Writer traces cover the explicit exchanges after ordinary activation. Expected timeouts on the isolation masks can be normal. Check the operation result and verification before interpreting any individual response. The data writer uses the additive `slix_writer_step_ex` API in 88.8. Install matching firmware and resources together.

## Custom NFC-V identifiers and 256-byte tags

The two tools in **NFC → Add Manually** work independently of the SLIX writer.

- **NFC-V 256 B (virtual)** creates a fresh blank ISO 15693 image with 64 four-byte blocks. Enter seven bytes after the required `E0` prefix, choose a name, then select the file under Saved to emulate it. Each file has its own UID. The [sample](../applications/debug/unit_tests/host/slix/Vanity256.nfc) is a test fixture. The editor starts cleared.
- **NFC-V check vanity** accepts all seven bytes after `E0` (14 hex digits) for one tag at a time. Present a blank 64 × 4 tag. A complete data read and 64 zero lock bytes are required. Compare the current and proposed UIDs. Retry rescans, Edit changes the suffix, and Virtual opens a new emulation image with the proposed UID.

Both editors keep only the ISO 15693 prefix `E0` fixed. For example, enter `42 DE AD BE EF CA FE` to produce `E0 42 DE AD BE EF CA FE`. The six bytes `DE AD BE EF CA FE` leave room for one more byte of your choice. Leading zeros are significant.

The [NXP UID layout](https://www.nxp.com/docs/en/data-sheet/SL2S2002_SL2S2102.pdf#page=12) assigns the second byte `04` to NXP. In `E0 04 01 …`, the third byte `01` and product bits in the fourth byte help [Flipper classify the tag](../lib/nfc/protocols/slix/slix.c). Choosing other values can change reader identification. A generic virtual image still has 64 four-byte blocks, regardless of the UID.

The live **SLIX prefix** indicator uses Flipper's base SLIX detector. The first three bytes must be `E0 04 01` and the fourth must satisfy `(byte & 0x18) == 0x10`. Written in binary that byte is `xxx10xxx`. Six bits in it and all 32 bits of the final four bytes are free. For a simple example, `E0 04 01 10 BE EF CA FE` passes this prefix check. The indicator leaves all seven input bytes editable. It makes no claim about the chip, available commands or user memory size.

Both tools leave physical UIDs untouched. See [Identify a destination](#identify-a-destination) for the separate read-only generation check.

## User data transfer and failure handling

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

The [host suite](../applications/debug/unit_tests/host/slix/) runs planner tests, the real file and stream code against synthetic saves, and a simulated transceiver below the production poller. It checks the frame and CRC, timeout selection, lost ACKs, changed destinations, locked blocks, interrupted writes, all 28 writes and zero writes on repeat. The [UID tests](../applications/debug/unit_tests/host/slix/test_uid.c) exercise all three profiles with two different identifiers, conflicting evidence, a second responding tag at every editable bit position, interrupted sequences and post-reset comparisons. These run on the host only. They cannot measure RF timing, test the GUI or confirm EEPROM retention.

Build the two packages separately. Use each package with its own resources and apps.

| Build | Command | Purpose |
| --- | --- | --- |
| Normal firmware | `./fbt COMPACT=1 DEBUG=0 updater_package` | NFC app and real radio |
| Unit-test firmware | `./fbt FIRMWARE_APP_SET=unit_tests updater_package` | Mock NFC transport and [paired poller/listener tests](../applications/debug/unit_tests/tests/nfc/slix_write_test.c) |

On the matching test installation run `unit_tests test_nfc` from the CLI. See [Unit tests](UnitTests.md). A successful cross-build only checks compilation and packaging.

## Hardware validation still required

### UID workflow

1. Use synthetic files. Check cancel, duplicate names, a preexisting shadow, SLIX and generic copies and reopen after restart. Confirm originals are unchanged. Check screen fit and Back, tap and long-press behavior with programming disabled or on a simulator first.
2. Record the read-only identification result, layout and status for each batch. Compare against a separate reader. Verify that identification, editing and leaving preview transmit no programming commands.
3. Only on a known, isolated expendable sample, capture one explicitly confirmed attempt. Record mask handling, special-register responses, timing and acknowledgements. Check UID and every other readable field after removing power with a second reader. Repeating the same UID must produce zero programming commands. Never finalize a sample to test this feature.

### Base SLIX data

1. Check the app menus, UID preview, legacy warning, cancellation and retry on the device. Use an emulated disposable image first. If the emulator lacks the required addressed commands, record that gap and keep the checks in place.
2. Use a known expendable base SLIX destination. Save an independent baseline including metadata and lock status. Change just block 12 in a synthetic source. With a second reader recording passively, check for one addressed write, readback of block 12 and a complete final read. Record time from request end to ACK start.
3. Remove the field and independently reread. Check all 112 bytes, identity, metadata and lock map. Repeat the transfer and check for zero write requests.
4. Test cancellation, tag swaps and a late locked conflict on prepared test targets. Avoid creating permanent locks for testing. Record chip identification, firmware revision, timing, first uncertain block and verification counts. Redact identifiers before sharing traces.
