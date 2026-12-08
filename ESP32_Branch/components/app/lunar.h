#pragma once

#include <stdbool.h>
#include <stdint.h>

#define LUNAR_YEAR_COUNT 200U

typedef struct {
    uint32_t new_year_day; /* days since 1900-01-31 of lunar 1/1 */
    uint16_t month_bits;   /* bit m-1 set when month m has 30 days */
    uint8_t leap_month;    /* 0 = no leap month */
    uint8_t leap_days;
} lunar_year_t;

typedef struct {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    bool leap;
} lunar_date_t;

extern const lunar_year_t lunar_years[LUNAR_YEAR_COUNT];

bool lunar_from_solar(int year, int month, int day, lunar_date_t *out);
const char *lunar_month_name(uint8_t month);
const char *lunar_day_name(uint8_t day);