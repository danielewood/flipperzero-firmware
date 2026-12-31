#include <nfc/protocols/slix/slix_poller.h>
#include "nfc_v_template.h"
#include <flipper_format/flipper_format_i.h>
#include <toolbox/stream/stream.h>
static unsigned tests;
static void ok(const char* name) {
    printf("ok %u %s\n", ++tests, name);
}
static const uint8_t uid[8] = {0xE0, 4, 1, 0x10, 0x11, 0x22, 0x33, 0x44};
static FlipperFormat* from_text(const char* s) {
    FlipperFormat* ff = flipper_format_string_alloc();
    assert(stream_write_cstring(flipper_format_get_raw_stream(ff), s) == strlen(s));
    assert(flipper_format_rewind(ff));
    return ff;
}
static void save_reload(SlixData* src, Iso15693_3ReadState state, bool locks) {
    src->iso15693_3_data->read_state = state;
    src->iso15693_3_data->security_complete = locks;
    src->capabilities = SlixCapabilitiesAcceptAllPasswords;
    src->system_info.lock_bits.eas = true;
    src->passwords[SlixPasswordTypeEasAfi] = 0x12345678;
    FlipperFormat* ff = flipper_format_string_alloc();
    assert(slix_save(src, ff));
    assert(flipper_format_rewind(ff));
    assert(flipper_format_key_exist(ff, "Read Complete") == (state != Iso15693_3ReadLegacy));
    assert(flipper_format_key_exist(ff, "Security Complete"));
    SlixData* dst = slix_alloc();
    memcpy(dst->iso15693_3_data->uid, uid, 8);
    assert(slix_load(dst, ff, 4));
    assert(dst->iso15693_3_data->read_state == state);
    assert(dst->iso15693_3_data->security_complete == locks);
    assert(dst->capabilities == src->capabilities && dst->system_info.lock_bits.eas);
    assert(dst->passwords[SlixPasswordTypeEasAfi] == 0x12345678);
    assert(slix_writer_is_supported(dst) == (state != Iso15693_3ReadIncomplete));
    assert(iso15693_3_is_equal(dst->iso15693_3_data, src->iso15693_3_data));
    slix_free(dst);
    flipper_format_free(ff);
}
static void sized(SlixData* src, unsigned n, bool legacy, unsigned count, bool expect) {
    char text[4096];
    char* ptr = text;
    if(!legacy)
        ptr += snprintf(
            ptr, sizeof(text) - (size_t)(ptr - text), "Lock DSFID: true\nLock AFI: true\n");
    ptr += snprintf(
        ptr,
        sizeof(text) - (size_t)(ptr - text),
        "Block Count: 28\nBlock Size: 04\nData Content:");
    for(unsigned i = 0; i < n; i++)
        ptr += snprintf(ptr, sizeof(text) - (size_t)(ptr - text), " %02X", i);
    ptr += snprintf(ptr, sizeof(text) - (size_t)(ptr - text), "\nSecurity Status:");
    for(unsigned i = 0; i < count; i++)
        ptr += snprintf(
            ptr, sizeof(text) - (size_t)(ptr - text), " %02X", legacy && !i ? 3 : i == count - 1);
    ptr += snprintf(
        ptr, sizeof(text) - (size_t)(ptr - text), "\nCapabilities: Default\nLock EAS: true\n");
    FlipperFormat* ff = from_text(text);
    Iso15693_3Data* d = src->iso15693_3_data;
    d->read_state = Iso15693_3ReadComplete;
    d->security_complete = true;
    assert(slix_load(src, ff, 4) == expect);
    assert(!d->security_complete);
    assert(d->read_state == (expect ? Iso15693_3ReadLegacy : Iso15693_3ReadIncomplete));
    assert(slix_writer_is_supported(src) == expect);
    if(expect) {
        assert(d->settings.lock_bits.dsfid && d->settings.lock_bits.afi);
        const uint8_t* s = simple_array_cget_data(d->block_security);
        for(int i = 0; i < 28; i++)
            assert(s[i] == (i == 27));
        const uint8_t* bytes = simple_array_cget_data(d->block_data);
        for(int i = 0; i < 112; i++)
            assert(bytes[i] == i);
        assert(src->system_info.lock_bits.eas);
    }
    flipper_format_free(ff);
}
static void test_slix_uid_prefix(void) {
    uint8_t candidate[] = {0xE0, 0x04, 0x01, 0x10, 0x11, 0x22, 0x33, 0x44};
    unsigned matched = 0;
    for(unsigned i = 0; i < 256; ++i) {
        candidate[3] = i;
        const bool slix = nfc_v_uid_has_slix_prefix(candidate);
        assert(slix == ((i & 0x18) == 0x10));
        matched += slix;
    }
    assert(matched == 64);
    candidate[3] = 0x10;
    for(size_t i = 0; i < 3; ++i) {
        candidate[i] ^= 1;
        assert(!nfc_v_uid_has_slix_prefix(candidate));
        candidate[i] ^= 1;
    }
    for(size_t i = 4; i < 8; ++i) {
        candidate[i] ^= 0xFF;
        assert(nfc_v_uid_has_slix_prefix(candidate));
    }
    ok("base SLIX UID indicator agrees with all 256 fourth-byte values");
    const uint8_t edited[] = {0xE0, 4, 1, 0x57, 0xDE, 0xAD, 0xBE, 0xEF};
    const uint8_t other[] = {0xE0, 4, 0xDE, 0xAD, 0xBE, 0xEF, 0xCA, 0xFE};
    const uint8_t slix2[] = {0xE0, 4, 1, 0x08, 0, 0, 0, 1};
    assert(nfc_v_uid_keep_slix(uid, edited));
    assert(!nfc_v_uid_keep_slix(uid, other));
    assert(!nfc_v_uid_keep_slix(uid, slix2));
    uint8_t slix2_edited[8];
    memcpy(slix2_edited, slix2, sizeof(slix2_edited));
    slix2_edited[7]++;
    assert(!nfc_v_uid_keep_slix(slix2, slix2_edited));
    assert(!nfc_v_uid_keep_slix(other, other));
    ok("saved UID copy keeps compatible SLIX metadata and rejects a subtype change");
}

static void test_vanity_preview(void) {
    Iso15693_3Data* tag = nfc_v_template_alloc();
    const uint8_t suffix[] = {0x42, 0xDE, 0xAD, 0xBE, 0xEF, 0xCA, 0xFE};
    memcpy(tag->uid + 1, suffix, sizeof(suffix));
    uint8_t proposed[8];
    assert(nfc_v_vanity_preview(tag, suffix, proposed) == NfcVVanityIncomplete);
    tag->read_state = Iso15693_3ReadComplete;
    assert(nfc_v_vanity_preview(tag, suffix, proposed) == NfcVVanityIncomplete);
    tag->security_complete = true;
    assert(nfc_v_vanity_preview(tag, suffix, proposed) == NfcVVanityMatches);
    const uint8_t before[] = {0xE0, 0x04, 0x01, 0x10, 0x11, 0x22, 0x33, 0x44};
    const uint8_t expected[] = {0xE0, 0x42, 0xDE, 0xAD, 0xBE, 0xEF, 0xCA, 0xFE};
    memcpy(tag->uid, before, 8);
    assert(nfc_v_vanity_preview(tag, suffix, proposed) == NfcVVanityReady);
    assert(!memcmp(proposed, expected, 8) && !memcmp(tag->uid, before, 8));
    // Vary all seven bytes independently. The detected manufacturer is not a constraint.
    for(size_t position = 0; position < NFC_VANITY_SUFFIX_SIZE; ++position) {
        uint8_t another[NFC_VANITY_SUFFIX_SIZE] = {};
        for(unsigned value = 0; value < 256; ++value) {
            another[position] = value;
            assert(nfc_v_vanity_preview(tag, another, proposed) == NfcVVanityReady);
            assert(proposed[0] == 0xE0 && !memcmp(proposed + 1, another, sizeof(another)));
        }
    }
    assert(!memcmp(tag->uid, before, 8));
    tag->system_info.block_count = 28;
    assert(nfc_v_vanity_preview(tag, suffix, proposed) == NfcVVanityWrongSize);
    tag->system_info.block_count = 32;
    tag->system_info.block_size = 8;
    assert(nfc_v_vanity_preview(tag, suffix, proposed) == NfcVVanityWrongSize);
    tag->system_info.block_count = 64;
    tag->system_info.block_size = 4;
    uint8_t* locks = simple_array_get_data(tag->block_security);
    locks[63] = 1;
    assert(nfc_v_vanity_preview(tag, suffix, proposed) == NfcVVanityLocked);
    locks[63] = 0;
    uint8_t* bytes = simple_array_get_data(tag->block_data);
    bytes[255] = 0x7A;
    assert(nfc_v_vanity_preview(tag, suffix, proposed) == NfcVVanityNotBlank);
    assert(bytes[255] == 0x7A && !memcmp(tag->uid, before, 8));
    iso15693_3_free(tag);
    ok("live 64x4 preview fixes only E0, rejects wrong size, locks and nonzero tail");
}

static void test_virtual_nfc_v(const char* path) {
    FILE* f = fopen(path, "rb");
    assert(f);
    char text[4096] = {};
    size_t length = fread(text, 1, sizeof(text) - 1, f);
    assert(length > 0 && feof(f));
    fclose(f);
    FlipperFormat* ff = from_text(text);
    Iso15693_3Data* image = iso15693_3_alloc();
    assert(flipper_format_read_hex(ff, "UID", image->uid, sizeof(image->uid)));
    assert(iso15693_3_load(image, ff, 4));
    flipper_format_free(ff);
    Iso15693_3Data* generated = nfc_v_template_alloc();
    assert(generated->uid[0] == 0xE0 && !memcmp(generated->uid + 1, (uint8_t[7]){0}, 7));
    assert(iso15693_3_set_uid(generated, image->uid, sizeof(image->uid)));
    assert(iso15693_3_is_equal(image, generated));
    assert(generated->system_info.block_count == 64 && generated->system_info.block_size == 4);
    assert(simple_array_get_count(generated->block_data) == 256);
    assert(simple_array_get_count(generated->block_security) == 64);
    assert(!generated->security_complete && generated->read_state == Iso15693_3ReadIncomplete);
    assert(image->read_state == Iso15693_3ReadIncomplete && !image->security_complete);
    SlixData source = {.iso15693_3_data = generated};
    assert(!slix_writer_is_supported(&source));
    const uint8_t custom[8] = {0xE0, 0x42, 1, 2, 3, 4, 5, 6};
    assert(iso15693_3_set_uid(generated, custom, sizeof(custom)));
    ff = flipper_format_string_alloc();
    assert(flipper_format_write_hex(ff, "UID", custom, sizeof(custom)));
    assert(iso15693_3_save(generated, ff) && flipper_format_rewind(ff));
    assert(flipper_format_read_hex(ff, "UID", image->uid, sizeof(image->uid)));
    assert(iso15693_3_load(image, ff, 4));
    assert(iso15693_3_is_equal(image, generated) && !memcmp(image->uid, custom, 8));
    flipper_format_free(ff);
    iso15693_3_free(generated);
    iso15693_3_free(image);
    ok("virtual NFC-V 256 byte template and custom UID round trip");
}

int main(int argc, char** argv) {
    assert(argc == 3);
    setvbuf(stdout, NULL, _IONBF, 0);
    test_virtual_nfc_v(argv[2]);
    test_slix_uid_prefix();
    test_vanity_preview();
    FILE* f = fopen(argv[1], "rb");
    assert(f);
    char text[4096] = {0};
    size_t n = fread(text, 1, sizeof(text) - 1, f);
    assert(n > 0 && feof(f));
    fclose(f);
    FlipperFormat* ff = from_text(text);
    SlixData* data = slix_alloc();
    Iso15693_3Data* d = data->iso15693_3_data;
    assert(flipper_format_read_hex(ff, "UID", d->uid, 8));
    assert(!memcmp(d->uid, uid, 8));
    assert(slix_load(data, ff, 4));
    assert(
        d->read_state == Iso15693_3ReadLegacy && !d->security_complete &&
        slix_writer_is_supported(data));
    flipper_format_free(ff);
    ok("synthetic .nfc fixture recognised as legacy");
    SlixData* edited = slix_alloc();
    slix_copy(edited, data);
    const uint8_t replacement[] = {0xE0, 4, 1, 0x10, 0xDE, 0xAD, 0xBE, 0xEF};
    assert(slix_set_uid(edited, replacement, sizeof(replacement)));
    assert(!memcmp(d->uid, uid, 8));
    assert(!memcmp(edited->iso15693_3_data->uid, replacement, 8));
    ff = flipper_format_string_alloc();
    assert(slix_save(edited, ff) && flipper_format_rewind(ff));
    SlixData* reloaded = slix_alloc();
    assert(slix_set_uid(reloaded, replacement, sizeof(replacement)));
    assert(slix_load(reloaded, ff, 4) && slix_is_equal(reloaded, edited));
    assert(reloaded->iso15693_3_data->read_state == d->read_state);
    flipper_format_free(ff);
    slix_free(reloaded);
    slix_free(edited);
    ok("edited SLIX copy reloads without altering the source or inventing read history");
    // One byte has an extra digit but the block count and token count still match.
    char* first_byte = strstr(text, "Data Content: 00");
    assert(first_byte && n + 1 < sizeof(text));
    first_byte += strlen("Data Content: 00");
    memmove(first_byte + 1, first_byte, strlen(first_byte) + 1);
    *first_byte = '1';
    ff = from_text(text);
    SlixData* invalid = slix_alloc();
    memcpy(invalid->iso15693_3_data->uid, uid, sizeof(uid));
    assert(!slix_load(invalid, ff, 4) && !slix_writer_is_supported(invalid));
    slix_free(invalid);
    flipper_format_free(ff);
    ok("overlong data token rejected");
    save_reload(data, Iso15693_3ReadComplete, true);
    ok("complete + SLIX fields");
    save_reload(data, Iso15693_3ReadComplete, false);
    ok("complete / status unknown");
    save_reload(data, Iso15693_3ReadIncomplete, false);
    ok("partial stays partial");
    save_reload(data, Iso15693_3ReadLegacy, false);
    ok("legacy stays legacy");
    sized(data, 112, true, 29, true);
    ok("legacy 03 header + last lock");
    save_reload(data, Iso15693_3ReadLegacy, false);
    ok("legacy lock roundtrip");
    sized(data, 112, false, 28, true);
    ok("modern separate lock bits + last lock");
    sized(data, 111, false, 28, false);
    ok("short data rejected and stale provenance cleared");
    sized(data, 113, false, 28, false);
    ok("extra data rejected");
    sized(data, 112, false, 27, false);
    ok("short status rejected");
    sized(data, 112, false, 29, false);
    ok("extra status rejected");
    sized(data, 112, true, 28, false);
    ok("short legacy map rejected");
    sized(data, 112, true, 30, false);
    ok("extra legacy map rejected");
    slix_free(data);
    printf("%u file test groups passed\n", tests);
    return 0;
}
