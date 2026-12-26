#ifndef __PARKING_H
#define __PARKING_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PARKING_CAPACITY       8U
#define PARKING_MESSAGE_LENGTH 22U

typedef enum
{
    PARKING_EVENT_ENTRY = 0,  /* 入场成功：不回复串口 */
    PARKING_EVENT_EXIT,       /* 出场成功：回复计费信息 */
    PARKING_EVENT_ERROR       /* 逻辑或格式错误：回复 Error */
} ParkingEvent;

typedef struct
{
    ParkingEvent event;
    char response[48];
} ParkingResult;

void Parking_Init(void);
ParkingResult Parking_ProcessMessage(const char *message);
void Parking_AdjustRates(int8_t delta_half_yuan);

uint8_t Parking_GetCnbrCount(void);
uint8_t Parking_GetVnbrCount(void);
uint8_t Parking_GetIdleCount(void);
uint16_t Parking_GetCnbrRateHalf(void);
uint16_t Parking_GetVnbrRateHalf(void);

#ifdef __cplusplus
}
#endif

#endif /* __PARKING_H */
