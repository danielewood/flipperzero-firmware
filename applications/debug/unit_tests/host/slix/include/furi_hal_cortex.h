#pragma once
typedef struct {
    uint32_t start;
} FuriHalCortexTimer;
FuriHalCortexTimer furi_hal_cortex_timer_get(uint32_t timeout);
uint32_t furi_hal_cortex_instructions_per_microsecond(void);
