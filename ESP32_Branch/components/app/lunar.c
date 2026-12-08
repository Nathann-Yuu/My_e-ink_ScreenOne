/**
 * @file  lunar.c
 * @brief 公历转农历（1900-2099），数据表由 Tools/mklunar.py 生成。
 */
#include "lunar.h"

#include <stddef.h>

#define LUNAR_EPOCH_YEAR 1900
#define LUNAR_EPOCH_MONTH 1
#define LUNAR_EPOCH_DAY 31

/* Howard Hinnant 的 civil-date 算法：公历日期 -> 距 1970-01-01 的天数。 */
static int32_t days_from_civil(int y, unsigned m, unsigned d)
{
    y -= (m <= 2U);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153U * (m + (m > 2U ? (unsigned)-3 : 9U)) + 2U) / 5U + d - 1U;
    unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;

    return (int32_t)(era * 146097 + (int)doe - 719468);
}

static const char *const s_months[13] = {
    "", "正月", "二月", "三月", "四月", "五月", "六月",
    "七月", "八月", "九月", "十月", "冬月", "腊月",
};

static const char *const s_days[31] = {
    "",
    "初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
    "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
    "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十",
};

bool lunar_from_solar(int year, int month, int day, lunar_date_t *out)
{
    if (out == NULL || year < 1900 || year > 2099 || month < 1 || month > 12) {
        return false;
    }

    int32_t index = days_from_civil(year, (unsigned)month, (unsigned)day)
                    - days_from_civil(LUNAR_EPOCH_YEAR, LUNAR_EPOCH_MONTH, LUNAR_EPOCH_DAY);

    uint32_t lo = 0U;
    uint32_t hi = LUNAR_YEAR_COUNT;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2U;

        if (lunar_years[mid].new_year_day <= (uint32_t)index) {
            lo = mid + 1U;
        } else {
            hi = mid;
        }
    }
    if (lo == 0U) {
        return false;
    }

    const lunar_year_t *ly = &lunar_years[lo - 1U];
    int32_t offset = index - (int32_t)ly->new_year_day;

    for (uint8_t m = 1U; m <= 12U; m++) {
        int32_t length = (ly->month_bits & (uint16_t)(1U << (m - 1U))) ? 30 : 29;

        if (offset < length) {
            out->year = (uint16_t)(LUNAR_EPOCH_YEAR + (lo - 1U));
            out->month = m;
            out->day = (uint8_t)(offset + 1);
            out->leap = false;
            return true;
        }
        offset -= length;

        if (ly->leap_month == m) {
            if (offset < (int32_t)ly->leap_days) {
                out->year = (uint16_t)(LUNAR_EPOCH_YEAR + (lo - 1U));
                out->month = m;
                out->day = (uint8_t)(offset + 1);
                out->leap = true;
                return true;
            }
            offset -= ly->leap_days;
        }
    }

    return false;
}

const char *lunar_month_name(uint8_t month)
{
    if (month < 1U || month > 12U) {
        return "?";
    }
    return s_months[month];
}

const char *lunar_day_name(uint8_t day)
{
    if (day < 1U || day > 30U) {
        return "?";
    }
    return s_days[day];
}