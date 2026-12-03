/* Carte microSD (voir sd.h). */
#include "sd.h"
#include "joystick.h"
#include "stm32h7xx_hal.h"

/* Broches du MFX (UM2525, tableau 17) */
#define MFX_SD_LDO_SEL   (1UL << 13) /* 0 : signaux de la carte en 2,9 V, 1 : en 1,8 V */
#define MFX_SD_DETECT    (1UL << 15) /* 0 : carte en place */

/* SDMMC1 : horloge noyau PLL1Q = 200 MHz ; bus à 200 / (2 x 4) = 25 MHz (vitesse normale,
 * sans passage en 1,8 V). */
#define SD_CLOCK_DIV     4U
#define SD_TIMEOUT_MS    1000U

static SD_HandleTypeDef hsd;

/* Appelée par HAL_SD_Init() : horloges et broches. */
void HAL_SD_MspInit(SD_HandleTypeDef *handle)
{
    GPIO_InitTypeDef gpio = {0};

    (void)handle;
    __HAL_RCC_SDMMC_CONFIG(RCC_SDMMCCLKSOURCE_PLL); /* PLL1Q */
    __HAL_RCC_SDMMC1_CLK_ENABLE();
    __HAL_RCC_SDMMC1_FORCE_RESET();
    __HAL_RCC_SDMMC1_RELEASE_RESET();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;

    /* Données D0 à D3 (PC8 à PC11) et commande (PD2) : rappel à 1 */
    gpio.Pull = GPIO_PULLUP;
    gpio.Alternate = GPIO_AF12_SDMMC1;
    gpio.Pin = GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11;
    HAL_GPIO_Init(GPIOC, &gpio);
    gpio.Pin = GPIO_PIN_2;
    HAL_GPIO_Init(GPIOD, &gpio);

    /* Horloge (PC12) */
    gpio.Pull = GPIO_NOPULL;
    gpio.Pin = GPIO_PIN_12;
    HAL_GPIO_Init(GPIOC, &gpio);

    /* Adaptateur de tension : sens de D0 (PC6) et de D1-D3 (PC7) */
    gpio.Alternate = GPIO_AF8_SDMMC1;
    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    HAL_GPIO_Init(GPIOC, &gpio);

    /* Sens de la commande (PB9) et retour d'horloge (PB8) */
    gpio.Alternate = GPIO_AF7_SDMMC1;
    gpio.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    HAL_GPIO_Init(GPIOB, &gpio);
}

int sd_setup(void)
{
    if (mfx_gpio_input_pullup(MFX_SD_DETECT) != 0 ||
        mfx_gpio_output(MFX_SD_LDO_SEL, 0) != 0) { /* reste en 2,9 V */
        return -1;
    }
    return 0;
}

int sd_present(void)
{
    uint32_t state;

    if (mfx_gpio_read(&state) != 0) {
        return -1;
    }
    return (state & MFX_SD_DETECT) == 0U;
}

/* Recopie un nombre de caractères tirés d'un mot, octet de poids fort en premier. */
static void copy_chars(char *dest, uint32_t word, unsigned count)
{
    for (unsigned i = 0; i < count; i++) {
        dest[i] = (char)(word >> (8U * (count - 1U - i)));
    }
    dest[count] = '\0';
}

int sd_open(sd_info_t *info)
{
    HAL_SD_CardInfoTypeDef card;
    HAL_SD_CardCIDTypeDef cid;
    uint32_t start = HAL_GetTick();

    if (hsd.State != HAL_SD_STATE_RESET) {
        (void)HAL_SD_DeInit(&hsd); /* carte déjà ouverte : on repart de zéro */
    }
    hsd.Instance = SDMMC1;
    hsd.Init.ClockEdge = SDMMC_CLOCK_EDGE_RISING;
    hsd.Init.ClockPowerSave = SDMMC_CLOCK_POWER_SAVE_DISABLE;
    hsd.Init.BusWide = SDMMC_BUS_WIDE_4B;
    /* L'horloge s'arrête quand la FIFO est pleine : pas de données perdues en lecture */
    hsd.Init.HardwareFlowControl = SDMMC_HARDWARE_FLOW_CONTROL_ENABLE;
    hsd.Init.ClockDiv = SD_CLOCK_DIV;

    if (HAL_SD_Init(&hsd) != HAL_OK ||
        HAL_SD_GetCardInfo(&hsd, &card) != HAL_OK ||
        HAL_SD_GetCardCID(&hsd, &cid) != HAL_OK) {
        return -1;
    }
    info->init_ms = HAL_GetTick() - start;
    info->high_capacity = (card.CardType == CARD_SDHC_SDXC);
    info->block_count = card.LogBlockNbr; /* blocs de 512 octets */
    info->clock_khz = HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SDMMC) / (2U * SD_CLOCK_DIV) / 1000U;
    info->manufacturer = cid.ManufacturerID;
    copy_chars(info->oem, cid.OEM_AppliID, 2U);
    copy_chars(info->product, cid.ProdName1, 4U);
    info->product[4] = (char)cid.ProdName2;
    info->product[5] = '\0';
    info->revision = cid.ProdRev;
    info->serial = cid.ProdSN;
    info->year = 2000U + ((cid.ManufactDate >> 4) & 0xFFU);
    info->month = cid.ManufactDate & 0x0FU;
    return 0;
}

uint32_t sd_error(void)
{
    return hsd.ErrorCode;
}

int sd_read(uint8_t *data, uint32_t block, uint32_t count)
{
    uint32_t start;

    if (hsd.State != HAL_SD_STATE_READY ||
        HAL_SD_ReadBlocks(&hsd, data, block, count, SD_TIMEOUT_MS) != HAL_OK) {
        return -1;
    }
    /* La carte doit revenir en attente avant la commande suivante */
    start = HAL_GetTick();
    while (HAL_SD_GetCardState(&hsd) != HAL_SD_CARD_TRANSFER) {
        if (HAL_GetTick() - start >= SD_TIMEOUT_MS) {
            return -1;
        }
    }
    return 0;
}

int sd_write(const uint8_t *data, uint32_t block, uint32_t count)
{
    if (hsd.State != HAL_SD_STATE_READY ||
        HAL_SD_WriteBlocks(&hsd, data, block, count, SD_TIMEOUT_MS) != HAL_OK) {
        return -1;
    }
    return 0;
}

int sd_ready(void)
{
    return HAL_SD_GetCardState(&hsd) == HAL_SD_CARD_TRANSFER;
}
