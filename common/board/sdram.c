/* SDRAM externe (voir sdram.h). */
#include "sdram.h"
#include "stm32h7xx_hal.h"

/* Broches FMC (UM2525), fonction alternative 12. Sélection PH6 (SDNE1) et PH7 (SDCKE1) :
 * banque SDRAM 2. */
#define PINS_D (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_14 | \
                GPIO_PIN_15)
#define PINS_E (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | \
                GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15)
#define PINS_F (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 | \
                GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15)
#define PINS_G (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_8 | GPIO_PIN_15)
#define PINS_H (GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | \
                GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15)
#define PINS_I (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 | \
                GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_9 | GPIO_PIN_10)

/* Horloge SDRAM : HCLK 200 MHz / 2 = 100 MHz, 10 ns par cycle */
#define COMMAND_TIMEOUT    0xFFFFU
#define REFRESH_COUNT      1542U  /* 64 ms / 4096 lignes = 15,6 µs, soit 1562 cycles, moins 20 */
#define MODE_REGISTER      0x0230U /* rafale de 1, latence CAS 3, écriture simple */

static SDRAM_HandleTypeDef sdram;

static void pins_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_GPIOI_CLK_ENABLE();

    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF12_FMC;
    gpio.Pin = PINS_D;
    HAL_GPIO_Init(GPIOD, &gpio);
    gpio.Pin = PINS_E;
    HAL_GPIO_Init(GPIOE, &gpio);
    gpio.Pin = PINS_F;
    HAL_GPIO_Init(GPIOF, &gpio);
    gpio.Pin = PINS_G;
    HAL_GPIO_Init(GPIOG, &gpio);
    gpio.Pin = PINS_H;
    HAL_GPIO_Init(GPIOH, &gpio);
    gpio.Pin = PINS_I;
    HAL_GPIO_Init(GPIOI, &gpio);
}

static int command(uint32_t mode, uint32_t refresh_number, uint32_t mode_register)
{
    FMC_SDRAM_CommandTypeDef cmd = {0};

    cmd.CommandMode            = mode;
    cmd.CommandTarget          = FMC_SDRAM_CMD_TARGET_BANK2;
    cmd.AutoRefreshNumber      = refresh_number;
    cmd.ModeRegisterDefinition = mode_register;
    return (HAL_SDRAM_SendCommand(&sdram, &cmd, COMMAND_TIMEOUT) == HAL_OK) ? 0 : -1;
}

/* Par défaut, le Cortex-M7 traite cette adresse comme un périphérique : accès non alignés
 * interdits. Région MPU : mémoire normale, sans cache, sans exécution. */
static void mpu_init(void)
{
    MPU_Region_InitTypeDef region = {0};

    HAL_MPU_Disable();
    region.Enable           = MPU_REGION_ENABLE;
    region.Number           = MPU_REGION_NUMBER0;
    region.BaseAddress      = SDRAM_ADDRESS;
    region.Size             = MPU_REGION_SIZE_32MB;
    region.AccessPermission = MPU_REGION_FULL_ACCESS;
    region.TypeExtField     = MPU_TEX_LEVEL1;
    region.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
    region.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;
    region.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    region.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    region.SubRegionDisable = 0x00U;
    HAL_MPU_ConfigRegion(&region);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT); /* ailleurs : réglages par défaut */
}

int sdram_init(void)
{
    FMC_SDRAM_TimingTypeDef timing = {0};

    __HAL_RCC_FMC_CLK_ENABLE();
    pins_init();

    sdram.Instance                = FMC_SDRAM_DEVICE;
    sdram.Init.SDBank             = FMC_SDRAM_BANK2;
    sdram.Init.ColumnBitsNumber   = FMC_SDRAM_COLUMN_BITS_NUM_9;
    sdram.Init.RowBitsNumber      = FMC_SDRAM_ROW_BITS_NUM_12;
    sdram.Init.MemoryDataWidth    = FMC_SDRAM_MEM_BUS_WIDTH_32;
    sdram.Init.InternalBankNumber = FMC_SDRAM_INTERN_BANKS_NUM_4;
    sdram.Init.CASLatency         = FMC_SDRAM_CAS_LATENCY_3;
    sdram.Init.WriteProtection    = FMC_SDRAM_WRITE_PROTECTION_DISABLE;
    sdram.Init.SDClockPeriod      = FMC_SDRAM_CLOCK_PERIOD_2;
    sdram.Init.ReadBurst          = FMC_SDRAM_RBURST_ENABLE;
    sdram.Init.ReadPipeDelay      = FMC_SDRAM_RPIPE_DELAY_0;

    timing.LoadToActiveDelay    = 2;
    timing.ExitSelfRefreshDelay = 7;
    timing.SelfRefreshTime      = 5;
    timing.RowCycleDelay        = 7;
    timing.WriteRecoveryTime    = 3;
    timing.RPDelay              = 2;
    timing.RCDDelay             = 2;
    if (HAL_SDRAM_Init(&sdram, &timing) != HAL_OK) {
        return -1;
    }

    /* Séquence de démarrage d'une SDRAM */
    if (command(FMC_SDRAM_CMD_CLK_ENABLE, 1, 0) != 0) {
        return -1;
    }
    HAL_Delay(1);
    if (command(FMC_SDRAM_CMD_PALL, 1, 0) != 0 ||
        command(FMC_SDRAM_CMD_AUTOREFRESH_MODE, 8, 0) != 0 ||
        command(FMC_SDRAM_CMD_LOAD_MODE, 1, MODE_REGISTER) != 0 ||
        HAL_SDRAM_ProgramRefreshRate(&sdram, REFRESH_COUNT) != HAL_OK) {
        return -1;
    }
    mpu_init();
    return 0;
}

static void check(sdram_report_t *report, volatile uint32_t *address, uint32_t expected)
{
    uint32_t read = *address;

    if (read != expected) {
        if (report->errors == 0U) {
            report->first_address = (uint32_t)address;
            report->expected = expected;
            report->read = read;
        }
        report->errors++;
    }
}

/* Valeur différente à chaque adresse : détecte aussi deux adresses confondues. */
static uint32_t pattern(uint32_t index, uint32_t invert)
{
    return ((index * 2654435761UL) ^ index) ^ invert;
}

void sdram_test(sdram_report_t *report)
{
    volatile uint32_t *memory = (volatile uint32_t *)SDRAM_ADDRESS;
    const uint32_t words = SDRAM_SIZE / sizeof(uint32_t);

    *report = (sdram_report_t){0};

    /* Chaque fil de données, un par un */
    for (uint32_t bit = 0; bit < 32U; bit++) {
        memory[bit] = 1UL << bit;
    }
    for (uint32_t bit = 0; bit < 32U; bit++) {
        check(report, &memory[bit], 1UL << bit);
    }

    /* Toute la mémoire, motif puis motif inversé : chaque bit passe par 0 et 1 */
    for (uint32_t pass = 0; pass < 2U; pass++) {
        uint32_t invert = (pass == 0U) ? 0U : 0xFFFFFFFFUL;

        for (uint32_t i = 0; i < words; i++) {
            memory[i] = pattern(i, invert);
        }
        for (uint32_t i = 0; i < words; i++) {
            check(report, &memory[i], pattern(i, invert));
        }
    }
}
