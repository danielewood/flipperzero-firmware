#include <nfc/protocols/slix/slix_poller.h>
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
int main(int argc, char** argv) {
    assert(argc == 2);
    setvbuf(stdout, NULL, _IONBF, 0);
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
