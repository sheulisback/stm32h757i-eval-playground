/* LEDs LD1 à LD4 (voir leds.h), actives à l'état bas. */
#include <string.h>

#include "leds.h"

#define LEDS_PORT GPIOK
#define LEDS_PINS (GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6)

static const struct {
    uint16_t pin;
    const char *name;
} leds[LED_COUNT] = {
    [LED_GREEN]  = {GPIO_PIN_3, "verte"},
    [LED_ORANGE] = {GPIO_PIN_4, "orange"},
    [LED_RED]    = {GPIO_PIN_5, "rouge"},
    [LED_BLUE]   = {GPIO_PIN_6, "bleue"},
};

void leds_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOK_CLK_ENABLE();
    leds_all_off(); /* niveau haut avant de passer en sortie */

    gpio.Pin   = LEDS_PINS;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LEDS_PORT, &gpio);
}

void leds_all_off(void)
{
    HAL_GPIO_WritePin(LEDS_PORT, LEDS_PINS, GPIO_PIN_SET);
}

void leds_on(led_t led)
{
    HAL_GPIO_WritePin(LEDS_PORT, leds[led].pin, GPIO_PIN_RESET);
}

void leds_toggle(led_t led)
{
    HAL_GPIO_TogglePin(LEDS_PORT, leds[led].pin);
}

const char *leds_name(led_t led)
{
    return leds[led].name;
}

led_t leds_find(const char *name)
{
    led_t led = LED_GREEN;

    while (led < LED_COUNT && strcmp(name, leds[led].name) != 0) {
        led++;
    }
    return led;
}
