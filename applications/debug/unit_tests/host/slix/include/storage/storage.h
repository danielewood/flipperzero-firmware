#pragma once
#define EXT_PATH(name) "/ext/" name
typedef struct Storage Storage;
typedef struct File File;
typedef int FS_AccessMode;
typedef int FS_OpenMode;
typedef int FS_Error;
enum {
    FSAM_READ,
    FSAM_WRITE,
    FSAM_READ_WRITE,
    FSOM_OPEN_EXISTING,
    FSOM_OPEN_APPEND,
    FSOM_CREATE_ALWAYS,
    FSOM_CREATE_NEW
};
typedef struct {
    uint64_t size;
    bool directory;
} FileInfo;
enum {
    FSE_OK,
    FSE_NOT_EXIST,
    FSE_DENIED
};
FS_Error storage_common_stat(Storage* storage, const char* path, FileInfo* info);
bool file_info_is_dir(const FileInfo* info);
File* storage_file_alloc(Storage* storage);
bool storage_file_open(File* file, const char* name, FS_AccessMode access, FS_OpenMode mode);
bool storage_file_sync(File* file);
bool storage_file_close(File* file);
void storage_file_free(File* file);
size_t storage_file_write(File* file, const void* data, size_t length);
FS_Error storage_common_remove(Storage* storage, const char* path);
