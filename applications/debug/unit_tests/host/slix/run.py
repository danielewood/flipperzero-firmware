"""Build and run the SLIX tests on a host computer without an NFC device."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
LIB = HERE.parents[4] / "lib"
ISO = LIB / "nfc/protocols/iso15693_3"
SLIX = LIB / "nfc/protocols/slix"
NFC_V_APP = LIB.parent / "applications/main/nfc/helpers/protocol_support/iso15693_3"


def run(output, *args, inputs=()):
    subprocess.run(
        [
            os.environ.get("CC", "clang"),
            "-std=gnu11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-O1",
            "-g",
            "-fsanitize=address,undefined",
            "-fno-sanitize-recover=all",
            "-o",
            output,
            *args,
        ],
        cwd=HERE,
        check=True,
    )
    subprocess.run([output, *inputs], cwd=HERE, check=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        run(
            Path(tmp) / "plan",
            "-I",
            SLIX,
            SLIX / "slix_write_plan.c",
            "test_plan.c",
        )
        # Only link the real protocol code reachable from this test. This keeps
        # the storage, scheduler, display and radio drivers out of the host build.
        flags = [
            "-ffreestanding",
            "-ffunction-sections",
            "-fdata-sections",
            "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections",
            "-I",
            "include",
            "-I",
            LIB,
            "-I",
            LIB / "flipper_format",
            "-I",
            LIB / "mlib",
            "-I",
            LIB.parent / "furi",
            "-include",
            "furi.h",
        ]
        shared = [
            LIB / "toolbox/simple_array.c",
            ISO / "iso15693_3.c",
            SLIX / "slix.c",
            SLIX / "slix_writer.c",
            SLIX / "slix_write_plan.c",
        ]
        transport = [
            *flags,
            *shared,
            "-I",
            NFC_V_APP,
            NFC_V_APP / "nfc_v_guard.c",
            NFC_V_APP / "nfc_v_trace.c",
            "test_storage.c",
            LIB / "toolbox/bit_buffer.c",
            LIB / "nfc/helpers/iso13239_crc.c",
            ISO / "iso15693_3_i.c",
            ISO / "iso15693_3_poller.c",
            ISO / "iso15693_3_poller_i.c",
        ]
        run(Path(tmp) / "writer", *transport, "test_writer.c")
        run(
            Path(tmp) / "uid",
            *transport,
            NFC_V_APP / "nfc_v_uid.c",
            "test_uid.c",
        )
        run(
            Path(tmp) / "files",
            *flags,
            *shared,
            # Existing MLib and FlipperFormat code assumes the ARM compiler and ABI.
            "-Wno-incompatible-pointer-types",
            "-Wno-format",
            "-Wno-gnu-folding-constant",
            "-Wno-c2x-extensions",
            "-I",
            NFC_V_APP,
            NFC_V_APP / "nfc_v_template.c",
            LIB.parent / "furi/core/string.c",
            LIB / "toolbox/hex.c",
            LIB / "toolbox/strint.c",
            LIB / "toolbox/stream/string_stream.c",
            LIB / "toolbox/stream/stream.c",
            LIB / "flipper_format/flipper_format.c",
            LIB / "flipper_format/flipper_format_stream.c",
            "test_files.c",
            inputs=["blank.nfc", "Vanity256.nfc"],
        )
