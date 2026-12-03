/* Liaison entre la bibliothèque ST USB Host et la HAL (pilote HCD), pour le port
 * USB OTG1 haute vitesse de la STM32H757I-EVAL : connecteur CN14, puce PHY externe
 * reliée en ULPI. D'après l'exemple ST STM32H747I-EVAL/Applications/USB_Host/MSC_Standalone
 * (STM32CubeH7 v1.13.0), partie haute vitesse uniquement.
 *
 * Alimentation 5 V de la clé : commandée par la puce PHY (use_external_vbus = 1), qui pilote
 * l'interrupteur U14 ; la LED verte LD5 s'allume quand la clé est alimentée. */
#include "usbh_core.h"
#include "usbh_msc.h"

HCD_HandleTypeDef hhcd;

/* ---------------------------------------------------------------------------
 * Ressources matérielles (appelées par la HAL)
 * ------------------------------------------------------------------------- */

void HAL_HCD_MspInit(HCD_HandleTypeDef *h)
{
    GPIO_InitTypeDef gpio = {0};

    if (h->Instance != USB1_OTG_HS) {
        return;
    }

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_GPIOI_CLK_ENABLE();

    /* Bus ULPI vers la puce PHY : toutes les broches en fonction alternative AF10 */
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF10_OTG1_HS;

    gpio.Pin = GPIO_PIN_5 | GPIO_PIN_3;                    /* CLK, D0 */
    HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_5 |      /* D1 à D7 */
               GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13;
    HAL_GPIO_Init(GPIOB, &gpio);
    gpio.Pin = GPIO_PIN_0;                                 /* STP */
    HAL_GPIO_Init(GPIOC, &gpio);
    gpio.Pin = GPIO_PIN_4;                                 /* NXT */
    HAL_GPIO_Init(GPIOH, &gpio);
    gpio.Pin = GPIO_PIN_11;                                /* DIR */
    HAL_GPIO_Init(GPIOI, &gpio);

    __HAL_RCC_USB1_OTG_HS_ULPI_CLK_ENABLE();
    __HAL_RCC_USB1_OTG_HS_CLK_ENABLE();

    HAL_NVIC_SetPriority(OTG_HS_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(OTG_HS_IRQn);
}

void HAL_HCD_MspDeInit(HCD_HandleTypeDef *h)
{
    if (h->Instance != USB1_OTG_HS) {
        return;
    }
    HAL_NVIC_DisableIRQ(OTG_HS_IRQn);
    __HAL_RCC_USB1_OTG_HS_CLK_DISABLE();
    __HAL_RCC_USB1_OTG_HS_ULPI_CLK_DISABLE();
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_5 | GPIO_PIN_3);
    HAL_GPIO_DeInit(GPIOB, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_5 |
                           GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13);
    HAL_GPIO_DeInit(GPIOC, GPIO_PIN_0);
    HAL_GPIO_DeInit(GPIOH, GPIO_PIN_4);
    HAL_GPIO_DeInit(GPIOI, GPIO_PIN_11);
}

void OTG_HS_IRQHandler(void)
{
    HAL_HCD_IRQHandler(&hhcd);
}

/* ---------------------------------------------------------------------------
 * Événements HAL -> bibliothèque USB Host
 * ------------------------------------------------------------------------- */

void HAL_HCD_SOF_Callback(HCD_HandleTypeDef *h)          { USBH_LL_IncTimer(h->pData); }
void HAL_HCD_Connect_Callback(HCD_HandleTypeDef *h)      { USBH_LL_Connect(h->pData); }
void HAL_HCD_Disconnect_Callback(HCD_HandleTypeDef *h)   { USBH_LL_Disconnect(h->pData); }
void HAL_HCD_PortEnabled_Callback(HCD_HandleTypeDef *h)  { USBH_LL_PortEnabled(h->pData); }
void HAL_HCD_PortDisabled_Callback(HCD_HandleTypeDef *h) { USBH_LL_PortDisabled(h->pData); }

void HAL_HCD_HC_NotifyURBChange_Callback(HCD_HandleTypeDef *h, uint8_t chnum,
                                         HCD_URBStateTypeDef urb_state)
{
    (void)h;
    (void)chnum;
    (void)urb_state;
}

/* ---------------------------------------------------------------------------
 * Bibliothèque USB Host -> HAL
 * ------------------------------------------------------------------------- */

USBH_StatusTypeDef USBH_LL_Init(USBH_HandleTypeDef *phost)
{
    hhcd.Instance                = USB1_OTG_HS;
    hhcd.Init.Host_channels      = 11;
    hhcd.Init.dma_enable         = 0;
    hhcd.Init.low_power_enable   = 0;
    hhcd.Init.phy_itface         = HCD_PHY_ULPI;
    hhcd.Init.Sof_enable         = 0;
    hhcd.Init.speed              = HCD_SPEED_HIGH;
    hhcd.Init.vbus_sensing_enable = 0;
    hhcd.Init.use_external_vbus  = 1;   /* la PHY commande l'alimentation de la clé */
    hhcd.Init.lpm_enable         = 0;

    hhcd.pData    = phost;
    phost->pData  = &hhcd;

    if (HAL_HCD_Init(&hhcd) != HAL_OK) {
        return USBH_FAIL;
    }
    USBH_LL_SetTimer(phost, HAL_HCD_GetCurrentFrame(&hhcd));
    return USBH_OK;
}

USBH_StatusTypeDef USBH_LL_DeInit(USBH_HandleTypeDef *phost)
{
    HAL_HCD_DeInit(phost->pData);
    return USBH_OK;
}

USBH_StatusTypeDef USBH_LL_Start(USBH_HandleTypeDef *phost)
{
    HAL_HCD_Start(phost->pData);
    return USBH_OK;
}

USBH_StatusTypeDef USBH_LL_Stop(USBH_HandleTypeDef *phost)
{
    HAL_HCD_Stop(phost->pData);
    return USBH_OK;
}

USBH_SpeedTypeDef USBH_LL_GetSpeed(USBH_HandleTypeDef *phost)
{
    switch (HAL_HCD_GetCurrentSpeed(phost->pData)) {
    case 0:
        return USBH_SPEED_HIGH;
    case 2:
        return USBH_SPEED_LOW;
    default:
        return USBH_SPEED_FULL;
    }
}

USBH_StatusTypeDef USBH_LL_ResetPort(USBH_HandleTypeDef *phost)
{
    HAL_HCD_ResetPort(phost->pData);
    return USBH_OK;
}

uint32_t USBH_LL_GetLastXferSize(USBH_HandleTypeDef *phost, uint8_t pipe)
{
    return HAL_HCD_HC_GetXferCount(phost->pData, pipe);
}

USBH_StatusTypeDef USBH_LL_DriverVBUS(USBH_HandleTypeDef *phost, uint8_t state)
{
    /* Rien à faire : l'alimentation est pilotée par la PHY (use_external_vbus).
     * On laisse le temps à la clé de démarrer. */
    (void)phost;
    (void)state;
    HAL_Delay(200);
    return USBH_OK;
}

USBH_StatusTypeDef USBH_LL_OpenPipe(USBH_HandleTypeDef *phost, uint8_t pipe, uint8_t epnum,
                                    uint8_t dev_address, uint8_t speed, uint8_t ep_type,
                                    uint16_t mps)
{
    HAL_HCD_HC_Init(phost->pData, pipe, epnum, dev_address, speed, ep_type, mps);
    return USBH_OK;
}

USBH_StatusTypeDef USBH_LL_ActivatePipe(USBH_HandleTypeDef *phost, uint8_t pipe)
{
    HAL_HCD_HC_Activate(phost->pData, pipe);
    return USBH_OK;
}

USBH_StatusTypeDef USBH_LL_ClosePipe(USBH_HandleTypeDef *phost, uint8_t pipe)
{
    HAL_HCD_HC_Halt(phost->pData, pipe);
    return USBH_OK;
}

USBH_StatusTypeDef USBH_LL_SubmitURB(USBH_HandleTypeDef *phost, uint8_t pipe, uint8_t direction,
                                     uint8_t ep_type, uint8_t token, uint8_t *pbuff,
                                     uint16_t length, uint8_t do_ping)
{
    HAL_HCD_HC_SubmitRequest(phost->pData, pipe, direction, ep_type, token, pbuff, length,
                             do_ping);
    return USBH_OK;
}

USBH_URBStateTypeDef USBH_LL_GetURBState(USBH_HandleTypeDef *phost, uint8_t pipe)
{
    return (USBH_URBStateTypeDef)HAL_HCD_HC_GetURBState(phost->pData, pipe);
}

USBH_StatusTypeDef USBH_LL_SetToggle(USBH_HandleTypeDef *phost, uint8_t pipe, uint8_t toggle)
{
    HCD_HandleTypeDef *h = phost->pData;

    if (h->hc[pipe].ep_is_in) {
        h->hc[pipe].toggle_in = toggle;
    } else {
        h->hc[pipe].toggle_out = toggle;
    }
    return USBH_OK;
}

uint8_t USBH_LL_GetToggle(USBH_HandleTypeDef *phost, uint8_t pipe)
{
    HCD_HandleTypeDef *h = phost->pData;

    return h->hc[pipe].ep_is_in ? h->hc[pipe].toggle_in : h->hc[pipe].toggle_out;
}

void USBH_Delay(uint32_t Delay)
{
    HAL_Delay(Delay);
}

/* ---------------------------------------------------------------------------
 * Mémoire statique de la classe MSC (seule allocation faite par la bibliothèque)
 * ------------------------------------------------------------------------- */

static uint32_t msc_memory[(sizeof(MSC_HandleTypeDef) / 4U) + 1U];

void *USBH_static_malloc(uint32_t size)
{
    return (size <= sizeof(msc_memory)) ? msc_memory : NULL;
}

void USBH_static_free(void *p)
{
    (void)p;
}
