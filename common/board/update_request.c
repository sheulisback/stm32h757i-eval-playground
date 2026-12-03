/* Demande de mise à jour à travers un reset (voir update_request.h). */
#include "update_request.h"
#include "stm32h7xx_hal.h"

/* Accès au domaine de sauvegarde : horloge des registres de la RTC + déverrouillage (DBP).
 * Les registres de sauvegarde ne sont pas soumis à la protection en écriture de la RTC. */
static void backup_access_enable(void)
{
    __HAL_RCC_RTC_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
}

void update_request_set(void)
{
    backup_access_enable();
    RTC->BKP0R = UPDATE_REQUEST_MAGIC;
}

int update_request_take(void)
{
    int requested;

    backup_access_enable();
    requested = (RTC->BKP0R == UPDATE_REQUEST_MAGIC);
    RTC->BKP0R = 0;
    return requested;
}
