#include "parking.h"

#include <stdio.h>
#include <string.h>

static int g_checks = 0;

#define CHECK(condition) do { \
    ++g_checks; \
    if (!(condition)) { \
        printf("CHECK FAILED at line %d: %s\n", __LINE__, #condition); \
        return 0; \
    } \
} while (0)

static int CheckMessage(const char *message, ParkingEvent expected_event, const char *expected_response)
{
    ParkingResult result = Parking_ProcessMessage(message);
    ++g_checks;
    if ((result.event != expected_event) || (strcmp(result.response, expected_response) != 0))
    {
        printf("MESSAGE FAILED: %s\n", message);
        printf("  expected event=%d response=[%s]\n", (int)expected_event, expected_response);
        printf("  actual   event=%d response=[%s]\n", (int)result.event, result.response);
        return 0;
    }
    return 1;
}

static int TestInitialAndExample(void)
{
    Parking_Init();
    CHECK(Parking_GetIdleCount() == 8U);
    CHECK(Parking_GetCnbrCount() == 0U);
    CHECK(Parking_GetVnbrCount() == 0U);
    CHECK(Parking_GetCnbrRateHalf() == 7U);
    CHECK(Parking_GetVnbrRateHalf() == 4U);
    CHECK(CheckMessage("VNBR:D583:200202120000", PARKING_EVENT_ENTRY, ""));
    CHECK(Parking_GetVnbrCount() == 1U);
    CHECK(Parking_GetIdleCount() == 7U);
    CHECK(CheckMessage("VNBR:D583:200202213205", PARKING_EVENT_EXIT, "VNBR:D583:10:20.00"));
    CHECK(Parking_GetVnbrCount() == 0U);
    CHECK(Parking_GetIdleCount() == 8U);
    return 1;
}

static int TestFormatsAndDates(void)
{
    Parking_Init();
    CHECK(CheckMessage("", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("VNBR:D583:20020212000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("XNBR:D583:200202120000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("VNBR-D583:200202120000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("VNBR:D 83:200202120000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("VNBR:D583:20020212000x", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("VNBR:D583:201302120000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("VNBR:D583:210229120000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("VNBR:D583:200202126000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("CNBR:LEAP:200229120000", PARKING_EVENT_ENTRY, ""));
    CHECK(CheckMessage("CNBR:LEAP:200301000000", PARKING_EVENT_EXIT, "CNBR:LEAP:12:42.00"));
    CHECK(Parking_GetIdleCount() == 8U);
    return 1;
}

static int TestDurationAndRates(void)
{
    Parking_Init();
    CHECK(CheckMessage("CNBR:A392:200202120000", PARKING_EVENT_ENTRY, ""));
    CHECK(CheckMessage("CNBR:A392:200202130000", PARKING_EVENT_EXIT, "CNBR:A392:1:3.50"));
    CHECK(CheckMessage("CNBR:A392:200202120000", PARKING_EVENT_ENTRY, ""));
    CHECK(CheckMessage("CNBR:A392:200202130001", PARKING_EVENT_EXIT, "CNBR:A392:2:7.00"));
    CHECK(CheckMessage("CNBR:ZERO:200202120000", PARKING_EVENT_ENTRY, ""));
    CHECK(CheckMessage("CNBR:ZERO:200202120000", PARKING_EVENT_EXIT, "CNBR:ZERO:0:0.00"));

    Parking_AdjustRates(1);
    CHECK(Parking_GetCnbrRateHalf() == 8U);
    CHECK(Parking_GetVnbrRateHalf() == 5U);
    Parking_AdjustRates(-1);
    CHECK(Parking_GetCnbrRateHalf() == 7U);
    CHECK(Parking_GetVnbrRateHalf() == 4U);
    {
        int i;
        for (i = 0; i < 10; ++i) Parking_AdjustRates(-1);
    }
    CHECK(Parking_GetCnbrRateHalf() == 0U);
    CHECK(Parking_GetVnbrRateHalf() == 0U);
    Parking_AdjustRates(1);
    CHECK(CheckMessage("CNBR:HALF:200202120000", PARKING_EVENT_ENTRY, ""));
    CHECK(CheckMessage("CNBR:HALF:200202120001", PARKING_EVENT_EXIT, "CNBR:HALF:1:0.50"));
    return 1;
}

static int TestLogicErrorsAndFullLot(void)
{
    int i;
    char message[23];
    Parking_Init();
    CHECK(CheckMessage("CNBR:TIME:200202120000", PARKING_EVENT_ENTRY, ""));
    CHECK(CheckMessage("CNBR:TIME:200202110000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("VNBR:TIME:200202130000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("CNBR:TIME:200202130000", PARKING_EVENT_EXIT, "CNBR:TIME:1:3.50"));

    Parking_Init();
    for (i = 0; i < 8; ++i)
    {
        sprintf(message, "CNBR:C%03d:200202120000", i);
        CHECK(CheckMessage(message, PARKING_EVENT_ENTRY, ""));
    }
    CHECK(Parking_GetIdleCount() == 0U);
    CHECK(CheckMessage("CNBR:C008:200202120000", PARKING_EVENT_ERROR, "Error"));
    CHECK(CheckMessage("CNBR:C000:200202130000", PARKING_EVENT_EXIT, "CNBR:C000:1:3.50"));
    CHECK(CheckMessage("VNBR:N001:200202130000", PARKING_EVENT_ENTRY, ""));
    CHECK(Parking_GetIdleCount() == 0U);
    CHECK(Parking_GetVnbrCount() == 1U);
    return 1;
}

int main(void)
{
    if (!TestInitialAndExample()) return 1;
    if (!TestFormatsAndDates()) return 1;
    if (!TestDurationAndRates()) return 1;
    if (!TestLogicErrorsAndFullLot()) return 1;
    printf("ALL_TESTS_PASSED=%d\n", g_checks);
    return 0;
}
