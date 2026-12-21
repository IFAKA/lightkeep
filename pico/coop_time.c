/* coop_time.c - the board's microsecond clock for src/coop.c (the Mac hosts have hal_time_us in their own HAL). */
#include <stdint.h>
#include "pico/time.h"

uint32_t hal_time_us(void) { return time_us_32(); }
