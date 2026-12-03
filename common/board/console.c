/* Console série de la STM32H757I-EVAL (voir console.h). */
#include "console.h"
#include "stm32h7xx_hal.h"

static UART_HandleTypeDef console_uart;
static int console_ready;

void console_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();

    gpio.Pin       = GPIO_PIN_14 | GPIO_PIN_15;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF4_USART1;
    HAL_GPIO_Init(GPIOB, &gpio);

    console_uart.Instance          = USART1;
    console_uart.Init.BaudRate     = 115200;
    console_uart.Init.WordLength   = UART_WORDLENGTH_8B;
    console_uart.Init.StopBits     = UART_STOPBITS_1;
    console_uart.Init.Parity       = UART_PARITY_NONE;
    console_uart.Init.Mode         = UART_MODE_TX_RX;
    console_uart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    console_uart.Init.OverSampling = UART_OVERSAMPLING_16;
    console_ready = (HAL_UART_Init(&console_uart) == HAL_OK);
}

void console_deinit(void)
{
    if (console_ready) {
        HAL_UART_DeInit(&console_uart);
        HAL_GPIO_DeInit(GPIOB, GPIO_PIN_14 | GPIO_PIN_15);
        __HAL_RCC_USART1_CLK_DISABLE();
        console_ready = 0;
    }
}

/* Sortie de printf (newlib) : "\n" devient "\r\n" pour les terminaux. */
int _write(int file, char *ptr, int len)
{
    (void)file;
    if (!console_ready) {
        return len;
    }
    for (int i = 0; i < len; i++) {
        if (ptr[i] == '\n') {
            HAL_UART_Transmit(&console_uart, (uint8_t *)"\r", 1, 10);
        }
        HAL_UART_Transmit(&console_uart, (uint8_t *)&ptr[i], 1, 10);
    }
    return len;
}
