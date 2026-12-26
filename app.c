#include "app.h"
#include "parking.h"

#include <string.h>

#define LCD_PAGE_DATA 0U
#define LCD_PAGE_PARA 1U
#define PWM_COMPARE_OFF 0U
#define PWM_COMPARE_ON 200U
#define UART_FRAME_GAP_MS 20U
#define KEY_SCAN_PERIOD_MS 10U

TIM_HandleTypeDef htim3;
UART_HandleTypeDef huart1;

static uint8_t g_page = LCD_PAGE_DATA;
static uint8_t g_pwm_enabled = 0U;
static uint8_t g_lcd_dirty = 1U;
static uint32_t g_last_key_tick = 0U;
static uint32_t g_last_lcd_tick = 0U;

static uint8_t g_rx_byte;
static uint8_t g_rx_buffer[32];
static volatile uint8_t g_rx_length = 0U;
static volatile uint8_t g_rx_overflow = 0U;
static volatile uint32_t g_last_rx_tick = 0U;

static uint8_t g_key_candidate[4] = {0U, 0U, 0U, 0U};
static uint8_t g_key_stable[4] = {0U, 0U, 0U, 0U};
static uint8_t g_key_debounce[4] = {0U, 0U, 0U, 0U};

static void MX_TIM3_Init(void);
static void MX_USART1_UART_Init(void);
static void App_UartProcess(void);
static uint8_t App_ScanKey(void);
static void App_HandleKey(uint8_t key);
static void App_UpdateLeds(void);
static void App_RenderLcd(void);

static void App_LcdPrint(uint8_t line, const char *text)
{
    char padded[21];
    size_t length;
    memset(padded, ' ', 20U);
    padded[20] = '\0';
    length = strlen(text);
    if (length > 20U)
    {
        length = 20U;
    }
    memcpy(padded, text, length);
    LCD_DisplayStringLine(line, (u8 *)padded);
}

static void App_WriteLeds(uint8_t ld1_on, uint8_t ld2_on)
{
    /* LED与LCD共用PC8～PC15，更新后通过PD2锁存，互不影响。 */
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_8 | GPIO_PIN_9, GPIO_PIN_SET);
    if (ld1_on)
    {
        HAL_GPIO_WritePin(GPIOC, GPIO_PIN_8, GPIO_PIN_RESET);
    }
    if (ld2_on)
    {
        HAL_GPIO_WritePin(GPIOC, GPIO_PIN_9, GPIO_PIN_RESET);
    }
    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_2, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_2, GPIO_PIN_RESET);
}

static void App_UpdateLeds(void)
{
    static uint8_t last_state = 0xFFU;
    uint8_t state = 0U;
    if (Parking_GetIdleCount() > 0U)
    {
        state |= 0x01U;
    }
    if (g_pwm_enabled)
    {
        state |= 0x02U;
    }
    if (state != last_state)
    {
        App_WriteLeds((uint8_t)(state & 0x01U), (uint8_t)((state & 0x02U) != 0U));
        last_state = state;
    }
}

static void App_RenderLcd(void)
{
    char text[28];
    uint32_t cents;

    if (g_page == LCD_PAGE_DATA)
    {
        /* 行、列严格按题图：标题Line2，三个数据项Line4/6/8。 */
        App_LcdPrint(Line2, "       Data");
        sprintf(text, "   CNBR:%u", (unsigned int)Parking_GetCnbrCount());
        App_LcdPrint(Line4, text);
        sprintf(text, "   VNBR:%u", (unsigned int)Parking_GetVnbrCount());
        App_LcdPrint(Line6, text);
        sprintf(text, "   IDLE:%u", (unsigned int)Parking_GetIdleCount());
        App_LcdPrint(Line8, text);
    }
    else
    {
        App_LcdPrint(Line2, "       Para");
        cents = (uint32_t)Parking_GetCnbrRateHalf() * 50U;
        sprintf(text, "   CNBR:%lu.%02lu", (unsigned long)(cents / 100U),
                (unsigned long)(cents % 100U));
        App_LcdPrint(Line4, text);
        cents = (uint32_t)Parking_GetVnbrRateHalf() * 50U;
        sprintf(text, "   VNBR:%lu.%02lu", (unsigned long)(cents / 100U),
                (unsigned long)(cents % 100U));
        App_LcdPrint(Line6, text);
        App_LcdPrint(Line8, "");
    }
}

static uint8_t App_ScanKey(void)
{
    static GPIO_TypeDef *const ports[4] = {GPIOB, GPIOB, GPIOB, GPIOA};
    static const uint16_t pins[4] = {GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2, GPIO_PIN_0};
    uint8_t i;

    for (i = 0U; i < 4U; ++i)
    {
        uint8_t sample = (HAL_GPIO_ReadPin(ports[i], pins[i]) == GPIO_PIN_RESET) ? 1U : 0U;
        if (sample == g_key_candidate[i])
        {
            if (g_key_debounce[i] < 3U)
            {
                ++g_key_debounce[i];
            }
        }
        else
        {
            g_key_candidate[i] = sample;
            g_key_debounce[i] = 1U;
        }

        /* 每10ms采样一次，连续3次一致才改变稳定状态。 */
        if ((g_key_debounce[i] >= 3U) && (g_key_stable[i] != g_key_candidate[i]))
        {
            g_key_stable[i] = g_key_candidate[i];
            if (g_key_stable[i] == 1U)
            {
                return (uint8_t)(i + 1U); /* 只在按下沿产生一次事件 */
            }
        }
    }
    return 0U;
}

static void App_HandleKey(uint8_t key)
{
    if (key == 1U)
    {
        g_page = (g_page == LCD_PAGE_DATA) ? LCD_PAGE_PARA : LCD_PAGE_DATA;
        LCD_Clear(Black);
        LCD_SetBackColor(Black);
        LCD_SetTextColor(White);
        g_lcd_dirty = 1U;
    }
    else if ((key == 2U) && (g_page == LCD_PAGE_PARA))
    {
        Parking_AdjustRates(1); /* 两种费率同时增加0.5元 */
        g_lcd_dirty = 1U;
    }
    else if ((key == 3U) && (g_page == LCD_PAGE_PARA))
    {
        Parking_AdjustRates(-1); /* 两种费率同时减少0.5元，最低为0 */
        g_lcd_dirty = 1U;
    }
    else if (key == 4U)
    {
        g_pwm_enabled = (g_pwm_enabled == 0U) ? 1U : 0U;
        /* 定时器持续运行，改比较值即可在20% PWM与持续低电平之间切换。 */
        __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_2,
                              g_pwm_enabled ? PWM_COMPARE_ON : PWM_COMPARE_OFF);
    }
}

static void App_UartProcess(void)
{
    uint8_t length = 0U;
    uint8_t frame[32];
    uint32_t now = HAL_GetTick();

    /* 最后一字节后空闲20ms即认为一帧结束，同时兼容有无换行的串口助手。 */
    __disable_irq();
    if ((g_rx_length > 0U) && ((now - g_last_rx_tick) >= UART_FRAME_GAP_MS))
    {
        length = g_rx_length;
        memcpy(frame, (const void *)g_rx_buffer, length);
        g_rx_length = 0U;
        g_rx_overflow = 0U;
    }
    __enable_irq();

    if (length > 0U)
    {
        ParkingResult result;
        frame[length] = '\0';
        while ((length > 0U) && ((frame[length - 1U] == '\r') || (frame[length - 1U] == '\n')))
        {
            frame[--length] = '\0';
        }

        result = Parking_ProcessMessage((const char *)frame);
        if (result.response[0] != '\0')
        {
            HAL_UART_Transmit(&huart1, (uint8_t *)result.response,
                              (uint16_t)strlen(result.response), 100U);
        }
        g_lcd_dirty = 1U;
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        if (g_rx_length < 31U)
        {
            g_rx_buffer[g_rx_length++] = g_rx_byte;
        }
        else
        {
            g_rx_overflow = 1U;
        }
        g_last_rx_tick = HAL_GetTick();
        HAL_UART_Receive_IT(&huart1, &g_rx_byte, 1U);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        /* 出现溢出等错误后丢弃残缺帧，并立即恢复下一帧接收。 */
        g_rx_length = 0U;
        g_rx_overflow = 0U;
        HAL_UART_Receive_IT(&huart1, &g_rx_byte, 1U);
    }
}

static void MX_TIM3_Init(void)
{
    TIM_OC_InitTypeDef sConfigOC = {0};

    /* 80MHz / (39+1) / (999+1) = 2000Hz。 */
    htim3.Instance = TIM3;
    htim3.Init.Prescaler = 39U;
    htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim3.Init.Period = 999U;
    htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_PWM_Init(&htim3) != HAL_OK)
    {
        Error_Handler();
    }

    sConfigOC.OCMode = TIM_OCMODE_PWM1;
    sConfigOC.Pulse = PWM_COMPARE_OFF;
    sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
    sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
    if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_2) != HAL_OK)
    {
        Error_Handler();
    }
    HAL_TIM_MspPostInit(&htim3);
}

static void MX_USART1_UART_Init(void)
{
    huart1.Instance = USART1;
    huart1.Init.BaudRate = 9600U;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    huart1.Init.ClockPrescaler = UART_PRESCALER_DIV1;
    huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
    if (HAL_UART_Init(&huart1) != HAL_OK)
    {
        Error_Handler();
    }
}

void App_Init(void)
{
    MX_TIM3_Init();
    MX_USART1_UART_Init();

    /* 先锁存全部LED熄灭，再初始化与LED共用GPIO的LCD。 */
    App_WriteLeds(0U, 0U);
    LCD_Init();
    LCD_Clear(Black);
    LCD_SetBackColor(Black);
    LCD_SetTextColor(White);

    Parking_Init();
    if (HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_2) != HAL_OK)
    {
        Error_Handler();
    }
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_2, PWM_COMPARE_OFF);
    HAL_UART_Receive_IT(&huart1, &g_rx_byte, 1U);

    g_last_key_tick = HAL_GetTick();
    g_last_lcd_tick = g_last_key_tick;
    g_lcd_dirty = 1U;
    App_RenderLcd();
    App_UpdateLeds();
}

void App_Loop(void)
{
    uint32_t now;
    uint8_t key;

    App_UartProcess();
    now = HAL_GetTick();

    if ((now - g_last_key_tick) >= KEY_SCAN_PERIOD_MS)
    {
        g_last_key_tick = now;
        key = App_ScanKey();
        if (key != 0U)
        {
            App_HandleKey(key);
        }
    }

    if (g_lcd_dirty && ((now - g_last_lcd_tick) >= 50U))
    {
        App_RenderLcd();
        g_last_lcd_tick = now;
        g_lcd_dirty = 0U;
    }
    App_UpdateLeds();
}
