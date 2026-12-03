/* Écran DSI (voir lcd.h). */
#include "lcd.h"
#include "otm8009a.h"
#include "stm32h7xx_hal.h"

/* Reset de l'écran (actif à l'état bas) et rétroéclairage (UM2525) */
#define RESET_PORT       GPIOF
#define RESET_PIN        GPIO_PIN_10
#define BACKLIGHT_PORT   GPIOA
#define BACKLIGHT_PIN    GPIO_PIN_6

#define DSI_CHANNEL      0U

/* PLL du DSI sur HSE 25 MHz : 25 / 5 x 2 x 100 = 1 GHz (VCO), soit 500 Mbit/s par voie et une
 * horloge d'octet de 62,5 MHz. Horloge d'échappement : 62,5 / 4 = 15,6 MHz (20 au plus). */
#define DSI_NDIV         100U
#define DSI_ESCAPE_DIV   4U
#define LANE_BYTE_KHZ    62500U

/* PLL3 : 25 / 5 (M) x 132 (N) = 660 MHz (VCO), / 24 (R) = 27,5 MHz par pixel.
 * Image : (800 + 70) x (480 + 32) pixels, marges comprises, soit 62 images par seconde. */
#define PIXEL_KHZ        27500U

#define HSA              OTM8009A_800X480_HSYNC
#define HBP              OTM8009A_800X480_HBP
#define HFP              OTM8009A_800X480_HFP
#define VSA              OTM8009A_800X480_VSYNC
#define VBP              OTM8009A_800X480_VBP
#define VFP              OTM8009A_800X480_VFP

/* Durées en cycles d'octet DSI à partir d'un nombre de pixels */
#define PIXELS_TO_LANE(p) (((p) * LANE_BYTE_KHZ) / PIXEL_KHZ)

static DSI_HandleTypeDef dsi;
static LTDC_HandleTypeDef ltdc;
static OTM8009A_Object_t panel;
static uint8_t panel_id;

static void pins_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    HAL_GPIO_WritePin(RESET_PORT, RESET_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(BACKLIGHT_PORT, BACKLIGHT_PIN, GPIO_PIN_RESET);

    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin   = RESET_PIN;
    HAL_GPIO_Init(RESET_PORT, &gpio);
    gpio.Pin   = BACKLIGHT_PIN;
    HAL_GPIO_Init(BACKLIGHT_PORT, &gpio);
}

static void reset_panel(void)
{
    HAL_GPIO_WritePin(RESET_PORT, RESET_PIN, GPIO_PIN_RESET);
    HAL_Delay(20);
    HAL_GPIO_WritePin(RESET_PORT, RESET_PIN, GPIO_PIN_SET);
    HAL_Delay(150);
}

static int clocks_init(void)
{
    RCC_PeriphCLKInitTypeDef clk = {0};

    clk.PeriphClockSelection = RCC_PERIPHCLK_DSI | RCC_PERIPHCLK_LTDC;
    clk.DsiClockSelection    = RCC_DSICLKSOURCE_PHY;
    clk.PLL3.PLL3M           = 5;
    clk.PLL3.PLL3N           = 132;
    clk.PLL3.PLL3P           = 2;
    clk.PLL3.PLL3Q           = 2;
    clk.PLL3.PLL3R           = 24;
    clk.PLL3.PLL3RGE         = RCC_PLL3VCIRANGE_2; /* entrée PLL 5 MHz (plage 4-8 MHz) */
    clk.PLL3.PLL3VCOSEL      = RCC_PLL3VCOWIDE;
    clk.PLL3.PLL3FRACN       = 0;
    if (HAL_RCCEx_PeriphCLKConfig(&clk) != HAL_OK) {
        return -1;
    }
    __HAL_RCC_LTDC_CLK_ENABLE();
    __HAL_RCC_LTDC_FORCE_RESET();
    __HAL_RCC_LTDC_RELEASE_RESET();
    __HAL_RCC_DSI_CLK_ENABLE();
    __HAL_RCC_DSI_FORCE_RESET();
    __HAL_RCC_DSI_RELEASE_RESET();
    return 0;
}

/* Liaison DSI en mode vidéo. "video" sert ensuite à régler le LTDC. */
static int dsi_init(DSI_VidCfgTypeDef *video)
{
    DSI_PLLInitTypeDef pll = {0};
    DSI_PHY_TimerTypeDef phy = {0};
    DSI_LPCmdTypeDef low_power = {0};

    pll.PLLNDIV = DSI_NDIV;
    pll.PLLIDF  = DSI_PLL_IN_DIV5;
    pll.PLLODF  = DSI_PLL_OUT_DIV1;
    dsi.Instance                       = DSI;
    dsi.State                          = HAL_DSI_STATE_RESET;
    dsi.Init.AutomaticClockLaneControl = DSI_AUTO_CLK_LANE_CTRL_DISABLE;
    dsi.Init.TXEscapeCkdiv             = DSI_ESCAPE_DIV;
    dsi.Init.NumberOfLanes             = DSI_TWO_DATA_LANES;
    if (HAL_DSI_Init(&dsi, &pll) != HAL_OK) {
        return -1;
    }

    *video = (DSI_VidCfgTypeDef){0};
    video->VirtualChannelID             = DSI_CHANNEL;
    video->ColorCoding                  = DSI_RGB888;
    video->LooselyPacked                = DSI_LOOSELY_PACKED_DISABLE;
    video->Mode                         = DSI_VID_MODE_BURST; /* une ligne par paquet */
    video->PacketSize                   = LCD_WIDTH;
    video->NumberOfChunks               = 0;
    video->NullPacketSize               = 0xFFFU;
    video->HSPolarity                   = DSI_HSYNC_ACTIVE_HIGH;
    video->VSPolarity                   = DSI_VSYNC_ACTIVE_HIGH;
    video->DEPolarity                   = DSI_DATA_ENABLE_ACTIVE_HIGH;
    video->HorizontalSyncActive         = PIXELS_TO_LANE(HSA);
    video->HorizontalBackPorch          = PIXELS_TO_LANE(HBP);
    video->HorizontalLine               = PIXELS_TO_LANE(LCD_WIDTH + HSA + HBP + HFP);
    video->VerticalSyncActive           = VSA;
    video->VerticalBackPorch            = VBP;
    video->VerticalFrontPorch           = VFP;
    video->VerticalActive               = LCD_HEIGHT;
    /* Commandes à basse vitesse glissées dans les marges de l'image */
    video->LPCommandEnable              = DSI_LP_COMMAND_ENABLE;
    video->LPLargestPacketSize          = 16;
    video->LPVACTLargestPacketSize      = 0;
    video->LPHorizontalFrontPorchEnable = DSI_LP_HFP_ENABLE;
    video->LPHorizontalBackPorchEnable  = DSI_LP_HBP_ENABLE;
    video->LPVerticalActiveEnable       = DSI_LP_VACT_ENABLE;
    video->LPVerticalFrontPorchEnable   = DSI_LP_VFP_ENABLE;
    video->LPVerticalBackPorchEnable    = DSI_LP_VBP_ENABLE;
    video->LPVerticalSyncActiveEnable   = DSI_LP_VSYNC_ENABLE;
    video->FrameBTAAcknowledgeEnable    = DSI_FBTAA_DISABLE;

    phy.ClockLaneHS2LPTime  = 35;
    phy.ClockLaneLP2HSTime  = 35;
    phy.DataLaneHS2LPTime   = 35;
    phy.DataLaneLP2HSTime   = 35;
    phy.DataLaneMaxReadTime = 0;
    phy.StopWaitTime        = 10;

    low_power.LPGenShortWriteNoP  = DSI_LP_GSW0P_ENABLE;
    low_power.LPGenShortWriteOneP = DSI_LP_GSW1P_ENABLE;
    low_power.LPGenShortWriteTwoP = DSI_LP_GSW2P_ENABLE;
    low_power.LPGenShortReadNoP   = DSI_LP_GSR0P_ENABLE;
    low_power.LPGenShortReadOneP  = DSI_LP_GSR1P_ENABLE;
    low_power.LPGenShortReadTwoP  = DSI_LP_GSR2P_ENABLE;
    low_power.LPGenLongWrite      = DSI_LP_GLW_ENABLE;
    low_power.LPDcsShortWriteNoP  = DSI_LP_DSW0P_ENABLE;
    low_power.LPDcsShortWriteOneP = DSI_LP_DSW1P_ENABLE;
    low_power.LPDcsShortReadNoP   = DSI_LP_DSR0P_ENABLE;
    low_power.LPDcsLongWrite      = DSI_LP_DLW_ENABLE;
    low_power.LPMaxReadPacket     = DSI_LP_MRDP_ENABLE;
    low_power.AcknowledgeRequest  = DSI_ACKNOWLEDGE_DISABLE;

    if (HAL_DSI_ConfigVideoMode(&dsi, video) != HAL_OK ||
        HAL_DSI_ConfigPhyTimer(&dsi, &phy) != HAL_OK ||
        HAL_DSI_ConfigCommand(&dsi, &low_power) != HAL_OK) {
        return -1;
    }
    return 0;
}

/* LTDC : relit l'image en SDRAM, la convertit de RGB565 en RGB888 et l'envoie au DSI. */
static int ltdc_init(DSI_VidCfgTypeDef *video)
{
    LTDC_LayerCfgTypeDef layer = {0};

    ltdc.Instance                = LTDC;
    ltdc.State                   = HAL_LTDC_STATE_RESET;
    ltdc.Init.PCPolarity         = LTDC_PCPOLARITY_IPC;
    ltdc.Init.HorizontalSync     = HSA - 1;
    ltdc.Init.AccumulatedHBP     = HSA + HBP - 1;
    ltdc.Init.AccumulatedActiveW = LCD_WIDTH + HSA + HBP - 1;
    ltdc.Init.TotalWidth         = LCD_WIDTH + HSA + HBP + HFP - 1;
    if (HAL_LTDCEx_StructInitFromVideoConfig(&ltdc, video) != HAL_OK ||
        HAL_LTDC_Init(&ltdc) != HAL_OK) {
        return -1;
    }

    layer.WindowX0        = 0;
    layer.WindowX1        = LCD_WIDTH;
    layer.WindowY0        = 0;
    layer.WindowY1        = LCD_HEIGHT;
    layer.PixelFormat     = LTDC_PIXEL_FORMAT_RGB565;
    layer.FBStartAdress   = LCD_FRAMEBUFFER;
    layer.Alpha           = 255;
    layer.Alpha0          = 0;
    layer.BlendingFactor1 = LTDC_BLENDING_FACTOR1_CA;
    layer.BlendingFactor2 = LTDC_BLENDING_FACTOR2_CA;
    layer.ImageWidth      = LCD_WIDTH;
    layer.ImageHeight     = LCD_HEIGHT;
    return (HAL_LTDC_ConfigLayer(&ltdc, &layer, 0) == HAL_OK) ? 0 : -1;
}

/* Accès du pilote ST à la puce de l'écran. Taille 0 : un seul paramètre. */
static int32_t panel_write(uint16_t channel, uint16_t reg, uint8_t *data, uint16_t size)
{
    HAL_StatusTypeDef status;

    if (size <= 1U) {
        status = HAL_DSI_ShortWrite(&dsi, channel, DSI_DCS_SHORT_PKT_WRITE_P1, reg, data[0]);
    } else {
        status = HAL_DSI_LongWrite(&dsi, channel, DSI_DCS_LONG_PKT_WRITE, size, reg, data);
    }
    return (status == HAL_OK) ? 0 : -1;
}

static int32_t panel_read(uint16_t channel, uint16_t reg, uint8_t *data, uint16_t size)
{
    return (HAL_DSI_Read(&dsi, channel, data, size, DSI_DCS_SHORT_PKT_READ, reg, NULL) == HAL_OK)
               ? 0 : -1;
}

static int32_t panel_tick(void)
{
    return (int32_t)HAL_GetTick();
}

static lcd_status_t panel_init(void)
{
    OTM8009A_IO_t io = {
        .Address  = DSI_CHANNEL,
        .WriteReg = panel_write,
        .ReadReg  = panel_read,
        .GetTick  = panel_tick,
    };
    uint32_t id = 0;

    if (OTM8009A_RegisterBusIO(&panel, &io) != OTM8009A_OK) {
        return LCD_ERROR_PANEL;
    }
    if (OTM8009A_ReadID(&panel, &id) != OTM8009A_OK) {
        return LCD_ERROR_ID;
    }
    panel_id = (uint8_t)id;
    if (panel_id != LCD_OTM8009A_ID) {
        return LCD_ERROR_ID;
    }
    if (OTM8009A_Init(&panel, OTM8009A_FORMAT_RGB888, OTM8009A_ORIENTATION_LANDSCAPE) != OTM8009A_OK ||
        OTM8009A_DisplayOn(&panel) != OTM8009A_OK) {
        return LCD_ERROR_PANEL;
    }
    return LCD_OK;
}

lcd_status_t lcd_init(void)
{
    DSI_VidCfgTypeDef video;

    panel_id = 0;
    pins_init();
    if (clocks_init() != 0 || dsi_init(&video) != 0) {
        return LCD_ERROR_DSI;
    }
    /* L'écran doit se réveiller pendant que les voies sont au repos (LP-11), avant l'horloge à
     * haute vitesse lancée par HAL_DSI_Start. */
    reset_panel();

    lcd_fill(LCD_BLACK);
    if (ltdc_init(&video) != 0) {
        return LCD_ERROR_LTDC;
    }
    if (HAL_DSI_Start(&dsi) != HAL_OK ||
        /* retournement du bus : nécessaire pour que l'écran puisse répondre */
        HAL_DSI_ConfigFlowControl(&dsi, DSI_FLOW_CONTROL_BTA) != HAL_OK) {
        return LCD_ERROR_DSI;
    }
    HAL_Delay(10);

    lcd_status_t status = panel_init();
    if (status == LCD_OK) {
        HAL_GPIO_WritePin(BACKLIGHT_PORT, BACKLIGHT_PIN, GPIO_PIN_SET);
    }
    return status;
}

uint32_t lcd_id(void)
{
    return panel_id;
}

void lcd_fill(uint16_t color)
{
    volatile uint32_t *frame = (volatile uint32_t *)LCD_FRAMEBUFFER;
    uint32_t pair = ((uint32_t)color << 16) | color;

    for (uint32_t i = 0; i < LCD_FRAME_BYTES / 4U; i++) {
        frame[i] = pair;
    }
}

static void fill_rect(uint32_t x0, uint32_t y0, uint32_t width, uint32_t height, uint16_t color)
{
    volatile uint16_t *frame = (volatile uint16_t *)LCD_FRAMEBUFFER;

    for (uint32_t y = y0; y < y0 + height; y++) {
        for (uint32_t x = x0; x < x0 + width; x++) {
            frame[y * LCD_WIDTH + x] = color;
        }
    }
}

void lcd_bars(void)
{
    static const uint16_t colors[8] = {LCD_WHITE, LCD_YELLOW, LCD_CYAN, LCD_GREEN,
                                       LCD_MAGENTA, LCD_RED, LCD_BLUE, LCD_BLACK};
    const uint32_t size = 40U;

    for (uint32_t i = 0; i < 8U; i++) {
        fill_rect(i * LCD_WIDTH / 8U, 0, LCD_WIDTH / 8U, LCD_HEIGHT, colors[i]);
    }
    fill_rect(0, 0, size, size, LCD_RED);
    fill_rect(LCD_WIDTH - size, 0, size, size, LCD_GREEN);
    fill_rect(0, LCD_HEIGHT - size, size, size, LCD_BLUE);
    fill_rect(LCD_WIDTH - size, LCD_HEIGHT - size, size, size, LCD_WHITE);
}

void lcd_targets(void)
{
    static const uint16_t centers[][2] = {
        {40U, 40U}, {LCD_WIDTH - 40U, 40U}, {LCD_WIDTH - 40U, LCD_HEIGHT - 40U},
        {40U, LCD_HEIGHT - 40U}, {LCD_WIDTH / 2U, LCD_HEIGHT / 2U},
    };
    const uint32_t arm = 20U;  /* demi-longueur d'une branche */
    const uint32_t half = 1U;  /* épaisseur 3 points */

    lcd_fill(LCD_BLACK);
    for (unsigned i = 0; i < sizeof(centers) / sizeof(centers[0]); i++) {
        uint32_t x = centers[i][0];
        uint32_t y = centers[i][1];

        fill_rect(x - arm, y - half, 2U * arm + 1U, 2U * half + 1U, LCD_WHITE);
        fill_rect(x - half, y - arm, 2U * half + 1U, 2U * arm + 1U, LCD_WHITE);
    }
}
