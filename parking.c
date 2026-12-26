#include "parking.h"

#include <stdio.h>
#include <string.h>

typedef struct
{
    uint8_t used;
    char type[5];
    char id[5];
    uint32_t entry_seconds;
} ParkingSpot;

static ParkingSpot g_spots[PARKING_CAPACITY];
static uint16_t g_cnbr_rate_half = 7U; /* 7 * 0.5 = 3.50 元/小时 */
static uint16_t g_vnbr_rate_half = 4U; /* 4 * 0.5 = 2.00 元/小时 */

static ParkingResult Parking_MakeResult(ParkingEvent event, const char *response)
{
    ParkingResult result;
    result.event = event;
    result.response[0] = '\0';
    if (response != NULL)
    {
        /* 所有可能的合法输出均小于48字节，这里仍限制长度防止越界。 */
        strncpy(result.response, response, sizeof(result.response) - 1U);
        result.response[sizeof(result.response) - 1U] = '\0';
    }
    return result;
}

static ParkingResult Parking_MakeError(void)
{
    return Parking_MakeResult(PARKING_EVENT_ERROR, "Error");
}

static uint8_t Parking_IsLeapYear(uint16_t year)
{
    return (uint8_t)(((year % 4U == 0U) && (year % 100U != 0U)) || (year % 400U == 0U));
}

static uint8_t Parking_DaysInMonth(uint16_t year, uint8_t month)
{
    static const uint8_t days[12] = {31U, 28U, 31U, 30U, 31U, 30U,
                                     31U, 31U, 30U, 31U, 30U, 31U};
    if ((month == 2U) && Parking_IsLeapYear(year))
    {
        return 29U;
    }
    return days[month - 1U];
}

static uint8_t Parking_ParseFixedNumber(const char *text, uint8_t length, uint16_t *value)
{
    uint8_t i;
    uint16_t result = 0U;
    for (i = 0U; i < length; ++i)
    {
        if ((text[i] < '0') || (text[i] > '9'))
        {
            return 0U;
        }
        result = (uint16_t)(result * 10U + (uint16_t)(text[i] - '0'));
    }
    *value = result;
    return 1U;
}

static uint8_t Parking_ParseTime(const char *text, uint32_t *seconds)
{
    uint16_t yy, month, day, hour, minute, second;
    uint16_t year;
    uint16_t y;
    uint8_t m;
    uint32_t days = 0U;

    if (!Parking_ParseFixedNumber(text + 0U, 2U, &yy) ||
        !Parking_ParseFixedNumber(text + 2U, 2U, &month) ||
        !Parking_ParseFixedNumber(text + 4U, 2U, &day) ||
        !Parking_ParseFixedNumber(text + 6U, 2U, &hour) ||
        !Parking_ParseFixedNumber(text + 8U, 2U, &minute) ||
        !Parking_ParseFixedNumber(text + 10U, 2U, &second))
    {
        return 0U;
    }

    year = (uint16_t)(2000U + yy);
    if ((month < 1U) || (month > 12U) || (day < 1U) ||
        (day > Parking_DaysInMonth(year, (uint8_t)month)) ||
        (hour > 23U) || (minute > 59U) || (second > 59U))
    {
        return 0U;
    }

    /* 转为2000年以来的秒数；2099年前的结果可由uint32_t完整保存。 */
    for (y = 2000U; y < year; ++y)
    {
        days += 365U + (uint32_t)Parking_IsLeapYear(y);
    }
    for (m = 1U; m < month; ++m)
    {
        days += Parking_DaysInMonth(year, m);
    }
    days += (uint32_t)(day - 1U);
    *seconds = days * 86400U + (uint32_t)hour * 3600U +
               (uint32_t)minute * 60U + (uint32_t)second;
    return 1U;
}

static uint8_t Parking_ParseMessage(const char *message, char type[5], char id[5], uint32_t *seconds)
{
    uint8_t i;
    if ((message == NULL) || (strlen(message) != PARKING_MESSAGE_LENGTH))
    {
        return 0U;
    }
    if ((message[4] != ':') || (message[9] != ':'))
    {
        return 0U;
    }
    if ((memcmp(message, "CNBR", 4U) != 0) && (memcmp(message, "VNBR", 4U) != 0))
    {
        return 0U;
    }
    for (i = 5U; i <= 8U; ++i)
    {
        /* 编号固定4位，只接受可见ASCII字符，避免控制字符破坏回复格式。 */
        if (((uint8_t)message[i] < 33U) || ((uint8_t)message[i] > 126U))
        {
            return 0U;
        }
    }
    memcpy(type, message, 4U);
    type[4] = '\0';
    memcpy(id, message + 5U, 4U);
    id[4] = '\0';
    return Parking_ParseTime(message + 10U, seconds);
}

void Parking_Init(void)
{
    memset(g_spots, 0, sizeof(g_spots));
    g_cnbr_rate_half = 7U;
    g_vnbr_rate_half = 4U;
}

ParkingResult Parking_ProcessMessage(const char *message)
{
    char type[5];
    char id[5];
    uint32_t event_seconds;
    uint8_t i;
    int16_t found = -1;
    int16_t empty = -1;
    uint8_t cnbr = 0U;
    uint8_t vnbr = 0U;

    if (!Parking_ParseMessage(message, type, id, &event_seconds))
    {
        return Parking_MakeError();
    }

    for (i = 0U; i < PARKING_CAPACITY; ++i)
    {
        if (g_spots[i].used)
        {
            if (memcmp(g_spots[i].id, id, 4U) == 0)
            {
                found = (int16_t)i;
            }
            if (memcmp(g_spots[i].type, "CNBR", 4U) == 0)
            {
                ++cnbr;
            }
            else
            {
                ++vnbr;
            }
        }
        else if (empty < 0)
        {
            empty = (int16_t)i;
        }
    }

    if (found >= 0)
    {
        ParkingSpot *spot = &g_spots[(uint8_t)found];
        uint32_t duration;
        uint32_t hours;
        uint16_t rate_half;
        uint64_t fee_cents;
        if (memcmp(spot->type, type, 4U) != 0)
        {
            return Parking_MakeError();
        }
        if (event_seconds < spot->entry_seconds)
        {
            return Parking_MakeError();
        }

        duration = event_seconds - spot->entry_seconds;
        hours = (duration + 3599U) / 3600U; /* 不足1小时按1小时计费 */
        rate_half = (memcmp(type, "CNBR", 4U) == 0) ? g_cnbr_rate_half : g_vnbr_rate_half;
        fee_cents = (uint64_t)hours * (uint64_t)rate_half * 50ULL;

        {
            char response[48];
            sprintf(response, "%s:%s:%lu:%llu.%02llu", type, id,
                    (unsigned long)hours,
                    (unsigned long long)(fee_cents / 100ULL),
                    (unsigned long long)(fee_cents % 100ULL));
            memset(spot, 0, sizeof(*spot));
            return Parking_MakeResult(PARKING_EVENT_EXIT, response);
        }
    }

    /* 没找到同一编号即按入场处理；满场时不得覆盖已有车辆。 */
    if ((empty < 0) || ((uint16_t)cnbr + (uint16_t)vnbr >= PARKING_CAPACITY))
    {
        return Parking_MakeError();
    }

    g_spots[(uint8_t)empty].used = 1U;
    memcpy(g_spots[(uint8_t)empty].type, type, 5U);
    memcpy(g_spots[(uint8_t)empty].id, id, 5U);
    g_spots[(uint8_t)empty].entry_seconds = event_seconds;
    return Parking_MakeResult(PARKING_EVENT_ENTRY, NULL);
}

void Parking_AdjustRates(int8_t delta_half_yuan)
{
    if (delta_half_yuan > 0)
    {
        if (g_cnbr_rate_half < 65535U) ++g_cnbr_rate_half;
        if (g_vnbr_rate_half < 65535U) ++g_vnbr_rate_half;
    }
    else if (delta_half_yuan < 0)
    {
        if (g_cnbr_rate_half > 0U) --g_cnbr_rate_half;
        if (g_vnbr_rate_half > 0U) --g_vnbr_rate_half;
    }
}

uint8_t Parking_GetCnbrCount(void)
{
    uint8_t i, count = 0U;
    for (i = 0U; i < PARKING_CAPACITY; ++i)
        if (g_spots[i].used && (memcmp(g_spots[i].type, "CNBR", 4U) == 0)) ++count;
    return count;
}

uint8_t Parking_GetVnbrCount(void)
{
    uint8_t i, count = 0U;
    for (i = 0U; i < PARKING_CAPACITY; ++i)
        if (g_spots[i].used && (memcmp(g_spots[i].type, "VNBR", 4U) == 0)) ++count;
    return count;
}

uint8_t Parking_GetIdleCount(void)
{
    return (uint8_t)(PARKING_CAPACITY - Parking_GetCnbrCount() - Parking_GetVnbrCount());
}

uint16_t Parking_GetCnbrRateHalf(void) { return g_cnbr_rate_half; }
uint16_t Parking_GetVnbrRateHalf(void) { return g_vnbr_rate_half; }
