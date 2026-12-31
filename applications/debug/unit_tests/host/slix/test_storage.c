#include "test_storage.h"
#include <furi_hal_cortex.h>
#include "nfc_v_trace.h"

struct File {
    Storage* storage;
    bool log;
};

uint32_t furi_get_tick(void) {
    return 123;
}
FuriHalCortexTimer furi_hal_cortex_timer_get(uint32_t timeout) {
    static uint32_t time = UINT32_MAX - 8;
    assert(!timeout);
    time += 32;
    return (FuriHalCortexTimer){time};
}
uint32_t furi_hal_cortex_instructions_per_microsecond(void) {
    return 2;
}

FS_Error storage_common_stat(Storage* storage, const char* path, FileInfo* info) {
    if(storage->failed) return FSE_DENIED;
    if(!strcmp(path, "/ext/nfc")) {
        if(storage->missing_folder) return FSE_NOT_EXIST;
        info->directory = true;
        return FSE_OK;
    }
    if(!strcmp(path, NFC_V_TRACE_PATH)) {
        info->size = storage->size;
        return FSE_OK;
    }
    return !strcmp(path, storage->marker) ? FSE_OK : FSE_NOT_EXIST;
}

bool file_info_is_dir(const FileInfo* info) {
    return info->directory;
}

FS_Error storage_common_remove(Storage* storage, const char* path) {
    if(storage->failed || strcmp(path, storage->marker)) return FSE_DENIED;
    storage->marker[0] = 0;
    return FSE_OK;
}
File* storage_file_alloc(Storage* storage) {
    File* file = calloc(1, sizeof(File));
    file->storage = storage;
    return file;
}
bool storage_file_open(File* file, const char* name, FS_AccessMode access, FS_OpenMode mode) {
    Storage* sd = file->storage;
    sd->opens++;
    assert(access == FSAM_WRITE);
    if(sd->failed) return false;
    if(mode == FSOM_CREATE_NEW) {
        assert(strlen(name) < sizeof(sd->marker) && !sd->marker[0]);
        strcpy(sd->marker, name);
    } else {
        assert(!strcmp(name, NFC_V_TRACE_PATH));
        assert(mode == FSOM_CREATE_ALWAYS || mode == FSOM_OPEN_APPEND);
        if(mode == FSOM_CREATE_ALWAYS) {
            sd->log[0] = 0;
            sd->size = 0;
        }
        file->log = true;
    }
    return true;
}
bool storage_file_sync(File* file) {
    return !file->storage->failed;
}
bool storage_file_close(File* file) {
    UNUSED(file);
    return true;
}
void storage_file_free(File* file) {
    free(file);
}
size_t storage_file_write(File* file, const void* data, size_t length) {
    Storage* sd = file->storage;
    if(sd->fail_write) return 0;
    assert(file->log && sd->size + length < sizeof(sd->log));
    memcpy(sd->log + sd->size, data, length);
    sd->size += length;
    sd->log[sd->size] = 0;
    return length;
}
