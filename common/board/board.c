/* Carte STM32H757I-EVAL, Cortex-M7 seul : alimentation, horloge et LEDs.
 *
 * Le Cortex-M4 est maintenu à l'arrêt par l'option byte BCM4 = 0 : aucune
 * synchronisation entre cœurs (sémaphores HSEM) n'est donc nécessaire ici. */
#include "board.h"

/* Les LEDs de la carte sont actives à l'état bas (broche à 0 = LED allumée). */
#define LED_PORT      GPIOK
#define LED_GREEN_PIN GPIO_PIN_3 /* LD1 */
#define LED_RED_PIN   GPIO_PIN_5 /* LD3 */

static uint16_t led_pin(board_led_t led)
{
    return (led == BOARD_LED_GREEN) ? LED_GREEN_PIN : LED_RED_PIN;
}

static void board_led_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOK_CLK_ENABLE();

    /* Niveau haut avant de passer en sortie : les LEDs démarrent éteintes. */
    HAL_GPIO_WritePin(LED_PORT, LED_GREEN_PIN | LED_RED_PIN, GPIO_PIN_SET);

    gpio.Pin   = LED_GREEN_PIN | LED_RED_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_PORT, &gpio);
}

/* Alimentation et horloge, d'après les exemples ST de la STM32H747I-EVAL :
 *   - alimentation direct SMPS, échelle de tension VOS1 ;
 *   - PLL1 sur HSE 25 MHz : 25 / 5 (M) x 160 (N) = 800 MHz (VCO), / 2 (P) = 400 MHz ;
 *   - SYSCLK 400 MHz, AHB 200 MHz, APB1..4 100 MHz, 4 cycles d'attente flash. */
void board_clock_config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    /* La configuration d'alimentation ne s'écrit qu'une fois par mise sous tension :
     * elle doit correspondre au câblage de la carte (direct SMPS sur la H757I-EVAL). */
    if (HAL_PWREx_ConfigSupply(PWR_DIRECT_SMPS_SUPPLY) != HAL_OK) {
        board_error();
    }

    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {
    }

    osc.OscillatorType      = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState            = RCC_HSE_ON;
    osc.PLL.PLLState        = RCC_PLL_ON;
    osc.PLL.PLLSource       = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM            = 5;
    osc.PLL.PLLN            = 160;
    osc.PLL.PLLP            = 2;
    osc.PLL.PLLQ            = 4;
    osc.PLL.PLLR            = 2;
    osc.PLL.PLLRGE          = RCC_PLL1VCIRANGE_2; /* entrée PLL 5 MHz (plage 4-8 MHz) */
    osc.PLL.PLLVCOSEL       = RCC_PLL1VCOWIDE;
    osc.PLL.PLLFRACN        = 0;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        board_error();
    }

    clk.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_D1PCLK1 |
                         RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_D3PCLK1;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.SYSCLKDivider  = RCC_SYSCLK_DIV1;
    clk.AHBCLKDivider  = RCC_HCLK_DIV2;
    clk.APB3CLKDivider = RCC_APB3_DIV2;
    clk.APB1CLKDivider = RCC_APB1_DIV2;
    clk.APB2CLKDivider = RCC_APB2_DIV2;
    clk.APB4CLKDivider = RCC_APB4_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_4) != HAL_OK) {
        board_error();
    }
}

void board_init_basic(void)
{
    HAL_Init();
    board_led_init();
}

void board_init(void)
{
    /* LEDs d'abord (elles fonctionnent sur l'horloge HSI de démarrage),
     * pour pouvoir signaler un échec de la configuration d'horloge. */
    board_init_basic();
    board_clock_config();
}

void board_deinit(void)
{
    HAL_GPIO_WritePin(LED_PORT, LED_GREEN_PIN | LED_RED_PIN, GPIO_PIN_SET);
    HAL_GPIO_DeInit(LED_PORT, LED_GREEN_PIN | LED_RED_PIN);
    __HAL_RCC_GPIOK_CLK_DISABLE();
    HAL_DeInit();
}

void board_led_on(board_led_t led)
{
    HAL_GPIO_WritePin(LED_PORT, led_pin(led), GPIO_PIN_RESET);
}

void board_led_off(board_led_t led)
{
    HAL_GPIO_WritePin(LED_PORT, led_pin(led), GPIO_PIN_SET);
}

void board_led_toggle(board_led_t led)
{
    HAL_GPIO_TogglePin(LED_PORT, led_pin(led));
}

void board_button_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* Les broches démarrent en mode analogique (lues à 0) : passage en entrée. */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    gpio.Pin   = GPIO_PIN_0;
    gpio.Mode  = GPIO_MODE_INPUT;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOA, &gpio);
}

int board_button_pressed(void)
{
    return HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0) == GPIO_PIN_SET;
}

void board_error(void)
{
    __disable_irq();
    HAL_GPIO_WritePin(LED_PORT, LED_GREEN_PIN | LED_RED_PIN, GPIO_PIN_RESET);
    for (;;) {
    }
}
