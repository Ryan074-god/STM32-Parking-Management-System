#ifndef __APP_H
#define __APP_H

#include "main.h"

extern TIM_HandleTypeDef htim3;
extern UART_HandleTypeDef huart1;

void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);
void App_Init(void);
void App_Loop(void);

#endif /* __APP_H */
