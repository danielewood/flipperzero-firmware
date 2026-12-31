#pragma once
#include <storage/storage.h>

// Fake SD shared by the guard and trace exercises.
struct Storage {
    bool failed;
    bool fail_write;
    bool missing_folder;
    char marker[64];
    char log[16384];
    unsigned opens;
    uint64_t size;
};
