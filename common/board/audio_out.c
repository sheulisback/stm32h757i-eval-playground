/* Sortie audio SAI1 + DMA1 (voir audio_out.h). */
#include "audio_out.h"
#include "stm32h7xx_hal.h"

/* SAI1 bloc A, fonction alternative 6 : MCLK PE2, FS PE4, SCK PE5, SD PE6 */
#define SAI_PORT GPIOE
#define SAI_PINS (GPIO_PIN_2 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6)

static SAI_HandleTypeDef sai;
static DMA_HandleTypeDef sai_dma;
static volatile uint32_t error_count;

/* PLL2 sur HSE 25 MHz : 25 / 5 (M) x 68,8127 (N + FRACN/8192) = 344,064 MHz (VCO),
 * / 7 (P) = 49,152 MHz = 4 x 256 x 48 kHz. */
static int clock_init(void)
{
    RCC_PeriphCLKInitTypeDef clk = {0};

    clk.PeriphClockSelection = RCC_PERIPHCLK_SAI1;
    clk.Sai1ClockSelection   = RCC_SAI1CLKSOURCE_PLL2;
    clk.PLL2.PLL2M           = 5;
    clk.PLL2.PLL2N           = 68;
    clk.PLL2.PLL2P           = 7;
    clk.PLL2.PLL2Q           = 7;
    clk.PLL2.PLL2R           = 7;
    clk.PLL2.PLL2RGE         = RCC_PLL2VCIRANGE_2; /* entrée PLL 5 MHz (plage 4-8 MHz) */
    clk.PLL2.PLL2VCOSEL      = RCC_PLL2VCOWIDE;
    clk.PLL2.PLL2FRACN       = 6658;
    return (HAL_RCCEx_PeriphCLKConfig(&clk) == HAL_OK) ? 0 : -1;
}

static int dma_init(uint32_t irq_priority)
{
    __HAL_RCC_DMA1_CLK_ENABLE();

    sai_dma.Instance                 = DMA1_Stream0;
    sai_dma.Init.Request             = DMA_REQUEST_SAI1_A;
    sai_dma.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    sai_dma.Init.PeriphInc           = DMA_PINC_DISABLE;
    sai_dma.Init.MemInc              = DMA_MINC_ENABLE;
    sai_dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    sai_dma.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    sai_dma.Init.Mode                = DMA_CIRCULAR;
    sai_dma.Init.Priority            = DMA_PRIORITY_HIGH;
    sai_dma.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&sai_dma) != HAL_OK) {
        return -1;
    }
    __HAL_LINKDMA(&sai, hdmatx, sai_dma);

    HAL_NVIC_SetPriority(DMA1_Stream0_IRQn, irq_priority, 0U);
    HAL_NVIC_EnableIRQ(DMA1_Stream0_IRQn);
    return 0;
}

int audio_out_init(uint32_t irq_priority)
{
    GPIO_InitTypeDef gpio = {0};

    if (clock_init() != 0) {
        return -1;
    }
    __HAL_RCC_D2SRAM1_CLK_ENABLE(); /* tampons DMA */
    __HAL_RCC_SAI1_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

    gpio.Pin       = SAI_PINS;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_MEDIUM;
    gpio.Alternate = GPIO_AF6_SAI1;
    HAL_GPIO_Init(SAI_PORT, &gpio);

    sai.Instance             = SAI1_Block_A;
    sai.Init.AudioMode       = SAI_MODEMASTER_TX;
    sai.Init.Synchro         = SAI_ASYNCHRONOUS;
    sai.Init.SynchroExt      = SAI_SYNCEXT_DISABLE;
    sai.Init.MckOutput       = SAI_MCK_OUTPUT_ENABLE;
    sai.Init.OutputDrive     = SAI_OUTPUTDRIVE_ENABLE;
    sai.Init.NoDivider       = SAI_MASTERDIVIDER_ENABLE;
    sai.Init.FIFOThreshold   = SAI_FIFOTHRESHOLD_1QF;
    sai.Init.AudioFrequency  = SAI_AUDIO_FREQUENCY_MCKDIV;
    sai.Init.Mckdiv          = 4U; /* 49,152 MHz / 4 = MCLK 12,288 MHz = 256 x 48 kHz */
    sai.Init.MckOverSampling = SAI_MCK_OVERSAMPLING_DISABLE;
    sai.Init.MonoStereoMode  = SAI_STEREOMODE;
    sai.Init.CompandingMode  = SAI_NOCOMPANDING;
    sai.Init.TriState        = SAI_OUTPUT_NOTRELEASED;
    if (HAL_SAI_InitProtocol(&sai, SAI_I2S_STANDARD, SAI_PROTOCOL_DATASIZE_16BIT, 2U) != HAL_OK) {
        return -1;
    }
    return dma_init(irq_priority);
}

int audio_out_start(int16_t *buffer, uint32_t samples)
{
    return (HAL_SAI_Transmit_DMA(&sai, (uint8_t *)buffer, (uint16_t)samples) == HAL_OK) ? 0 : -1;
}

void audio_out_stop(void)
{
    HAL_SAI_DMAStop(&sai);
}

uint32_t audio_out_errors(void)
{
    return error_count;
}

__weak void audio_out_half_played(uint32_t half)
{
    (void)half;
}

void DMA1_Stream0_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&sai_dma);
}

void HAL_SAI_TxHalfCpltCallback(SAI_HandleTypeDef *hsai)
{
    (void)hsai;
    audio_out_half_played(0U);
}

void HAL_SAI_TxCpltCallback(SAI_HandleTypeDef *hsai)
{
    (void)hsai;
    audio_out_half_played(1U);
}

void HAL_SAI_ErrorCallback(SAI_HandleTypeDef *hsai)
{
    (void)hsai;
    error_count++;
}
