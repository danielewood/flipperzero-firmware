#pragma once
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
