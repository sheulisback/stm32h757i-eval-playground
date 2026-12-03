/* Gestionnaires d'interruptions et d'exceptions du Cortex-M7. */
#include "board.h"

/* Base de temps de la HAL (HAL_Delay, délais d'attente) : 1 ms.
 * "weak" : une application FreeRTOS le remplace par celui du noyau. */
__attribute__((weak)) void SysTick_Handler(void)
{
    HAL_IncTick();
}

void NMI_Handler(void)
{
    board_error();
}

void HardFault_Handler(void)
{
    board_error();
}

void MemManage_Handler(void)
{
    board_error();
}

/* "weak" : le bootloader MCUboot le remplace pour survivre aux erreurs ECC */
__attribute__((weak)) void BusFault_Handler(void)
{
    board_error();
}

void UsageFault_Handler(void)
{
    board_error();
}
