/* Application FreeRTOS derrière MCUboot (STM32H757I-EVAL, Cortex-M7 seul) : démarrage.
 *
 * Un fichier par matériel :
 *   main.c          base de temps de la HAL sur TIM6, crochets du noyau, main()
 *   app.h           déclarations partagées : modèle, bits de notification, fonctions
 *   model.c         modèle (LED, son, écran), groupe d'événements "système prêt", mutex I2C
 *   controller.c    tâche contrôleur : événements, chien de garde, confirmation de l'image
 *   inputs.c        entrées : potentiomètre, joystick, bouton WAKEUP, dalle tactile
 *   leds_task.c     sous-tâche clignoteur (LEDs)
 *   sound_task.c    sous-tâche son : mélodie (melody.c), SAI1 et DMA, codec audio
 *   display_task.c  sous-tâche écran : SDRAM, écran, interface LVGL (ui.c)
 *   storage_task.c  sous-tâche stockage : carte microSD
 *   commands.c      console : réception USART1, commandes, comptes rendus
 *
 * Variantes de test : APP_NO_CONFIRM (ne confirme jamais l'image),
 * APP_SIMULATE_HANG (le clignoteur se bloque avant son premier signe de vie).
 */
#include "app.h"

/* ===== Base de temps de la HAL sur TIM6 ================================== */

/* Horloge des timers de l'APB1 (TIM2 à TIM7) : PCLK1, doublée quand le diviseur APB1
 * est différent de 1. */
uint32_t apb1_timer_clock_hz(void)
{
    uint32_t clk = HAL_RCC_GetPCLK1Freq();

    if ((RCC->D2CFGR & RCC_D2CFGR_D2PPRE1_2) != 0U) {
        clk *= 2U;
    }
    return clk;
}

/* Remplace la version "weak" de la HAL. Appelée par HAL_Init() puis par
 * HAL_RCC_ClockConfig() à chaque changement d'horloge. */
HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    if (TickPriority >= (1UL << __NVIC_PRIO_BITS)) {
        return HAL_ERROR;
    }

    __HAL_RCC_TIM6_CLK_ENABLE();
    TIM6->CR1  = 0U;
    TIM6->PSC  = (apb1_timer_clock_hz() / 1000000U) - 1U; /* compteur à 1 MHz */
    TIM6->ARR  = (1000U * (uint32_t)uwTickFreq) - 1U; /* débordement toutes les uwTickFreq ms */
    TIM6->EGR  = TIM_EGR_UG;                         /* charge PSC et ARR */
    TIM6->SR   = 0U;
    TIM6->DIER = TIM_DIER_UIE;

    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, TickPriority, 0U);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
    uwTickPrio = TickPriority;

    TIM6->CR1 = TIM_CR1_CEN;
    return HAL_OK;
}

void HAL_SuspendTick(void)
{
    TIM6->DIER &= ~TIM_DIER_UIE;
}

void HAL_ResumeTick(void)
{
    TIM6->DIER |= TIM_DIER_UIE;
}

/* Remplace la version "weak" de la HAL : une tâche qui attend rend la main aux autres. */
void HAL_Delay(uint32_t Delay)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS(Delay) + 1U);
    } else {
        uint32_t start = HAL_GetTick();
        while ((HAL_GetTick() - start) <= Delay) {
        }
    }
}

/* Interruption partagée avec le DAC (non utilisé) */
void TIM6_DAC_IRQHandler(void)
{
    if ((TIM6->SR & TIM_SR_UIF) != 0U) {
        TIM6->SR = ~TIM_SR_UIF;
        HAL_IncTick();
    }
}

/* ===== Crochets du noyau et main() ======================================= */

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    (void)name;
    board_error();
}

void vApplicationMallocFailedHook(void)
{
    board_error();
}

extern const uint32_t g_pfnVectors[];

int main(void)
{
    /* Indispensable derrière un bootloader */
    SCB->VTOR = (uint32_t)g_pfnVectors;

    board_init();
    leds_init();
    watchdog_start();
    console_init();
    setvbuf(stdout, NULL, _IONBF, 0); /* printf sans tampon : l'écho et l'invite partent tout de suite */

    /* Erreur ECC sur la zone de suivi : erreur rendue au lieu d'un plantage */
    SCB->SHCSR |= SCB_SHCSR_BUSFAULTENA_Msk;

    printf("\nApplication FreeRTOS v%s (noyau %s)\n", APP_VERSION, tskKERNEL_VERSION_NUMBER);

    system_events = xEventGroupCreate();
    sound_events = xEventGroupCreate();
    i2c_mutex = xSemaphoreCreateMutex();
    if (system_events == NULL || sound_events == NULL || i2c_mutex == NULL) {
        board_error();
    }

    /* À partir de xTaskCreate, les interruptions de priorité 5 à 15 (dont la base de temps
     * HAL) restent masquées jusqu'au démarrage de l'ordonnanceur. */
    controller_start();

    vTaskStartScheduler();

    /* Atteint seulement si le tas est trop petit pour la tâche Idle */
    board_error();
}
