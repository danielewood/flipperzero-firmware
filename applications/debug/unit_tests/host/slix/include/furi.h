#pragma once

// Host substitutes for the OS. Model Flipper's zero-initialized heap.
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <stddef.h>
#include <stdbool.h>
#include <assert.h>
#include <string.h>
#define COUNT_OF(x)      (sizeof(x) / sizeof((x)[0]))
#define MIN(a, b)        ((a) < (b) ? (a) : (b))
#define MAX(a, b)        ((a) > (b) ? (a) : (b))
#define UNUSED(x)        ((void)(x))
#define FURI_BIT(x, b)   (((x) >> (b)) & 1U)
#define furi_assert(x)   assert(x)
#define furi_check(x)    assert(x)
#define furi_crash(...)  abort()
#define malloc(n)        calloc(1, (n))
#define furi_delay_ms(n) ((void)0)
uint32_t furi_get_tick(void);
#define _ATTRIBUTE(x) __attribute__(x)
#include <core/string.h>
