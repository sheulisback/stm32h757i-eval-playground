/* Application FreeRTOS derrière MCUboot (STM32H757I-EVAL, Cortex-M7 seul).
 *
 * Sections :
 *   1. Base de temps de la HAL sur TIM6 (SysTick est réservé au noyau)
 *   2. Modèle (état de la LED), bits de notification, groupe d'événements "système prêt"
 *   3. Sous-tâche clignoteur (vue)
 *   4. Potentiomètre : conversions ADC1 déclenchées par TIM3, lues en interruption
 *   5. Joystick : interruption EXTI8 (MFX), anti-rebond par minuterie logicielle, actions
 *   6. Sous-tâche son (vue) : mélodie (melody.c) jouée par SAI1 et DMA, codec audio
 *   7. Sous-tâche écran (vue) : mémoire SDRAM, interface graphique LVGL (ui.c)
 *   8. Console : réception par interruption USART1, commandes
 *   9. Tâche contrôleur : événements, supervision (chien de garde, confirmation), WAKEUP
 *  10. Crochets du noyau et main()
 *
 * Variantes de test : APP_NO_CONFIRM (ne confirme jamais l'image),
 * APP_SIMULATE_HANG (le clignoteur se bloque avant son premier signe de vie).
 */
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "audio_codec.h"
#include "audio_out.h"
#include "console.h"
#include "i2c_bus.h"
#include "joystick.h"
#include "lcd.h"
#include "leds.h"
#include "melody.h"
#include "sd.h"
#include "sdram.h"
#include "touch.h"
#include "ui.h"
#include "update_request.h"
#include "bootutil/bootutil_public.h"

#include "FreeRTOS.h"
#include "task.h"
#include "event_groups.h"
#include "semphr.h"
#include "timers.h"

#ifndef APP_VERSION
#define APP_VERSION "?"
#endif

/* ===== 1. Base de temps de la HAL sur TIM6 ================================== */

/* Horloge des timers de l'APB1 (TIM2 à TIM7) : PCLK1, doublée quand le diviseur APB1
 * est différent de 1. */
static uint32_t apb1_timer_clock_hz(void)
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

/* ===== 2. Modèle et notifications =========================================== */
/* Modèle : état de la LED, du son et de l'écran. Seul le contrôleur l'écrit ; les sous-tâches le
 * lisent.
 * Chaque champ tient dans un mot de 32 bits, écrit en une seule instruction.
 *
 * Bits de notification du contrôleur :
 *   NOTIFY_WAKEUP    interruption EXTI0 (bouton WAKEUP)
 *   NOTIFY_UART      interruption USART1 (caractère reçu)
 *   NOTIFY_HEARTBEAT clignoteur (signe de vie)
 *   NOTIFY_JOY       interruption EXTI8 (le MFX signale un appui du joystick)
 *   NOTIFY_JOY_STABLE minuterie anti-rebond du joystick arrivée à échéance
 *   NOTIFY_JOY_REPEAT minuterie de répétition (direction maintenue)
 *   NOTIFY_SOUND     tâche son (état du codec ou du son à afficher)
 *   NOTIFY_POT       interruption ADC (le potentiomètre a bougé)
 *   NOTIFY_DISPLAY   tâche écran (résultat à afficher)
 *   NOTIFY_TOUCH     minuterie de suivi du tactile (lire la dalle)
 *   NOTIFY_UI_ACTION tâche écran (un bouton de la page a été touché)
 *   NOTIFY_STORAGE   tâche stockage (compte rendu de la carte SD à afficher)
 * Bits de notification du clignoteur :
 *   NOTIFY_MODEL_CHANGED  contrôleur (couleur ou marche/arrêt : LEDs réinitialisées)
 *   NOTIFY_PERIOD_CHANGED contrôleur (demi-période : rythme modifié, LEDs inchangées)
 * Bits de notification de la tâche écran :
 *   NOTIFY_SDRAM_TEST     contrôleur (tester la SDRAM)
 *   NOTIFY_LCD_CHANGED    contrôleur (image à afficher modifiée)
 *   NOTIFY_UI_CHANGED     contrôleur (modèle modifié : interface à mettre à jour)
 * Bits de notification de la tâche stockage :
 *   NOTIFY_SD_INFO        contrôleur (identifier la carte SD)
 *   NOTIFY_SD_TEST        contrôleur (tester l'écriture sur la carte SD)
 * La tâche son, elle, attend un groupe d'événements (section 6). */

#define NOTIFY_WAKEUP         (1UL << 0)
#define NOTIFY_UART           (1UL << 1)
#define NOTIFY_HEARTBEAT      (1UL << 2)
#define NOTIFY_JOY            (1UL << 3)
#define NOTIFY_JOY_STABLE     (1UL << 4)
#define NOTIFY_JOY_REPEAT     (1UL << 5)
#define NOTIFY_SOUND          (1UL << 6)
#define NOTIFY_POT            (1UL << 7)
#define NOTIFY_DISPLAY        (1UL << 8)
#define NOTIFY_TOUCH          (1UL << 9)
#define NOTIFY_UI_ACTION      (1UL << 10)
#define NOTIFY_STORAGE        (1UL << 11)
#define NOTIFY_MODEL_CHANGED  (1UL << 0)
#define NOTIFY_PERIOD_CHANGED (1UL << 1)
#define NOTIFY_SDRAM_TEST     (1UL << 0)
#define NOTIFY_LCD_CHANGED    (1UL << 1)
#define NOTIFY_UI_CHANGED     (1UL << 2)
#define NOTIFY_SD_INFO        (1UL << 0)
#define NOTIFY_SD_TEST        (1UL << 1)

#define IRQ_PRIORITY_KERNEL  6U   /* >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY : appelle le noyau */

/* Demi-période : limites et pas du joystick */
#define HALF_PERIOD_MIN_MS   50U
#define HALF_PERIOD_MAX_MS   500U
#define HALF_PERIOD_STEP_MS  50U

typedef struct {
    volatile led_t color;
    volatile uint32_t running;        /* 1 : clignote, 0 : LED éteinte */
    volatile uint32_t half_period_ms; /* durée allumée (ou éteinte) */
} led_model_t;

static led_model_t model = {
    .color = LED_GREEN,
    .running = 1U,
    .half_period_ms = 250U,
};

static TaskHandle_t controller_handle;
static TaskHandle_t blinker_handle;
static TaskHandle_t display_handle;
static TaskHandle_t storage_handle;

/* Groupe d'événements "système prêt" : des bits d'état qui restent posés, positionnés par
 * plusieurs sources et attendus ensemble par le contrôleur avant de confirmer l'image.
 *   EVT_BLINKER_READY  clignoteur (première inversion de la LED)
 *   EVT_POT_READY      interruption ADC (première conversion) */
#define EVT_BLINKER_READY    (1UL << 0)
#define EVT_POT_READY        (1UL << 1)
#define EVT_ALL_READY        (EVT_BLINKER_READY | EVT_POT_READY)

static EventGroupHandle_t system_events;

/* Mutex du bus I2C1, partagé par le contrôleur (MFX) et la tâche son (codec). Remplace les
 * versions "weak" de i2c_bus.c, qui l'encadrent autour de chaque échange. Si la tâche son attend
 * le contrôleur, celui-ci prend sa priorité le temps de l'échange (héritage de priorité). */
#define I2C_LOCK_TIMEOUT_MS  100U

static SemaphoreHandle_t i2c_mutex;

int i2c_bus_lock(void)
{
    return (xSemaphoreTake(i2c_mutex, pdMS_TO_TICKS(I2C_LOCK_TIMEOUT_MS)) == pdTRUE) ? 0 : -1;
}

void i2c_bus_unlock(void)
{
    xSemaphoreGive(i2c_mutex);
}

/* Instant du dernier signe de vie attendu ou reçu (contrôleur seulement). */
static TickType_t heartbeat_tick;

#define SOUND_VOLUME_MAX     1000U

typedef struct {
    volatile uint32_t on;             /* 1 : la mélodie est jouée */
    volatile uint32_t volume;         /* 0 à SOUND_VOLUME_MAX */
} sound_model_t;

static sound_model_t sound_model = {
    .on = 0U,
    .volume = 0U,
};

typedef enum {
    PICTURE_BLACK,
    PICTURE_RED,
    PICTURE_GREEN,
    PICTURE_BLUE,
    PICTURE_WHITE,
    PICTURE_BARS,
    PICTURE_TARGETS, /* mire du tactile */
    PICTURE_LVGL, /* interface graphique */
    PICTURE_COUNT
} picture_t;

static volatile picture_t display_model = PICTURE_LVGL;
static volatile uint32_t pot_model; /* position du potentiomètre, en pour cent */

/* Contrôleur : prévient la tâche écran que le modèle a changé. */
static void ui_changed(void)
{
    if (display_handle != NULL) {
        xTaskNotify(display_handle, NOTIFY_UI_CHANGED, eSetBits);
    }
}

/* Contrôleur : prévient le clignoteur que le modèle a changé. */
static void model_changed(void)
{
    xTaskNotify(blinker_handle, NOTIFY_MODEL_CHANGED, eSetBits);
    ui_changed();
}

static void model_set_color(led_t color)
{
    model.color = color;
    model_changed();
}

static void model_set_running(uint32_t running)
{
    if (running == model.running) {
        return;
    }
    heartbeat_tick = xTaskGetTickCount(); /* surveillance reprise à partir de maintenant */
    model.running = running;
    model_changed();
}

static void model_set_half_period(uint32_t half_period_ms)
{
    model.half_period_ms = half_period_ms;
    xTaskNotify(blinker_handle, NOTIFY_PERIOD_CHANGED, eSetBits);
    ui_changed();
}

static void model_print(void)
{
    printf("LED %s, %s, demi-periode %lu ms\n", leds_name(model.color),
           model.running ? "clignote" : "arretee", (unsigned long)model.half_period_ms);
}

/* ===== 3. Sous-tâche clignoteur (vue) ======================================= */
/* Dort jusqu'à la prochaine inversion de la LED ou jusqu'à une notification du contrôleur.
 *   - échéance atteinte : inverse la LED et envoie un signe de vie ;
 *   - MODEL_CHANGED : applique couleur et marche/arrêt tout de suite ;
 *   - PERIOD_CHANGED : recalcule seulement l'échéance.
 * L'échéance est comptée depuis la dernière inversion (last_toggle) : des changements de
 * période rapprochés ne repoussent donc pas indéfiniment l'inversion suivante.
 * À l'arrêt, LED éteinte et attente sans délai : aucun réveil jusqu'au prochain ordre. */

#define BLINKER_PRIORITY       (tskIDLE_PRIORITY + 1U)
#define BLINKER_STACK_WORDS    256U

/* Temps restant avant la prochaine inversion, ou attente sans fin à l'arrêt. */
static TickType_t blinker_wait(TickType_t last_toggle)
{
    if (!model.running) {
        return portMAX_DELAY;
    }
    TickType_t period = pdMS_TO_TICKS(model.half_period_ms);
    TickType_t elapsed = xTaskGetTickCount() - last_toggle;
    return (elapsed >= period) ? 0U : (period - elapsed);
}

static void blinker_task(void *arg)
{
    (void)arg;
    led_t shown = model.color;
    TickType_t last_toggle = xTaskGetTickCount();

#ifdef APP_SIMULATE_HANG
    for (;;) {
    }
#endif

    for (;;) {
        uint32_t events = 0;

        if (xTaskNotifyWait(0U, UINT32_MAX, &events, blinker_wait(last_toggle)) == pdTRUE) {
            if ((events & NOTIFY_MODEL_CHANGED) == 0U) {
                continue; /* PERIOD_CHANGED seul : la boucle recalcule l'échéance */
            }
            /* Couleur ou marche/arrêt : on repart de LEDs éteintes */
            leds_all_off();
            shown = model.color;
            if (!model.running) {
                continue;
            }
            leds_on(shown);
        } else {
            leds_toggle(shown);
            xEventGroupSetBits(system_events, EVT_BLINKER_READY); /* état : sans effet s'il est déjà posé */
        }
        last_toggle = xTaskGetTickCount();
        xTaskNotify(controller_handle, NOTIFY_HEARTBEAT, eSetBits);
    }
}

/* ===== 4. Potentiomètre ===================================================== */
/* RV1 sur PA0_C (entrée analogique ADC12_INP0 : ADC1, canal 0). PA0_C et PA0 (WAKEUP) sont
 * deux pattes séparées tant que l'interrupteur SYSCFG_PMCR.PA0SO reste ouvert (état du reset).
 *   1. TIM3 déborde toutes les POT_PERIOD_MS et envoie TRGO à l'ADC (matériel seul) ;
 *   2. l'ADC1 convertit puis lève EOC -> interruption ADC_IRQHandler ;
 *   3. l'interruption lit ADC1->DR (ce qui efface EOC) et range la valeur (commande "pot") ;
 *   4. si la valeur s'écarte d'au moins POT_HYSTERESIS de la dernière valeur notifiée,
 *      l'interruption pose NOTIFY_POT chez le contrôleur (le bruit de mesure est ignoré).
 * La première conversion sert de référence : rien n'est notifié au démarrage. */

#define POT_PERIOD_MS        50U   /* 20 conversions par seconde */
#define POT_MAX              4095U /* 12 bits */
#define POT_HYSTERESIS       32U   /* environ 1 % de la course */
#define POT_OFF              64U   /* en dessous : butée basse, son arrêté */

static ADC_HandleTypeDef pot_adc;
static volatile uint32_t pot_value; /* dernière conversion (0 à POT_MAX) */
static volatile uint32_t pot_count; /* nombre de conversions depuis le démarrage */
static uint32_t pot_notified;       /* dernière valeur notifiée */

/* ADC1 : horloge per_ck (HSI 64 MHz) / 4 = 16 MHz, 12 bits, une conversion par front
 * montant de TIM3 TRGO, échantillonnage long (source de 10 kOhm). */
static void pot_adc_init(void)
{
    RCC_PeriphCLKInitTypeDef clk = {0};
    ADC_ChannelConfTypeDef channel = {0};

    __HAL_RCC_CLKP_CONFIG(RCC_CLKPSOURCE_HSI);
    clk.PeriphClockSelection = RCC_PERIPHCLK_ADC;
    clk.AdcClockSelection    = RCC_ADCCLKSOURCE_CLKP;
    if (HAL_RCCEx_PeriphCLKConfig(&clk) != HAL_OK) {
        board_error();
    }
    __HAL_RCC_ADC12_CLK_ENABLE();

    pot_adc.Instance                      = ADC1;
    pot_adc.Init.ClockPrescaler           = ADC_CLOCK_ASYNC_DIV4;
    pot_adc.Init.Resolution               = ADC_RESOLUTION_12B;
    pot_adc.Init.ScanConvMode             = ADC_SCAN_DISABLE;
    pot_adc.Init.EOCSelection             = ADC_EOC_SINGLE_CONV;
    pot_adc.Init.LowPowerAutoWait         = DISABLE;
    pot_adc.Init.ContinuousConvMode       = DISABLE;
    pot_adc.Init.NbrOfConversion          = 1;
    pot_adc.Init.DiscontinuousConvMode    = DISABLE;
    pot_adc.Init.ExternalTrigConv         = ADC_EXTERNALTRIG_T3_TRGO;
    pot_adc.Init.ExternalTrigConvEdge     = ADC_EXTERNALTRIGCONVEDGE_RISING;
    pot_adc.Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;
    pot_adc.Init.Overrun                  = ADC_OVR_DATA_OVERWRITTEN;
    pot_adc.Init.LeftBitShift             = ADC_LEFTBITSHIFT_NONE;
    pot_adc.Init.OversamplingMode         = DISABLE;
    if (HAL_ADC_Init(&pot_adc) != HAL_OK) {
        board_error();
    }

    channel.Channel      = ADC_CHANNEL_0;
    channel.Rank         = ADC_REGULAR_RANK_1;
    channel.SamplingTime = ADC_SAMPLETIME_810CYCLES_5; /* environ 50 µs à 16 MHz */
    channel.SingleDiff   = ADC_SINGLE_ENDED;
    channel.OffsetNumber = ADC_OFFSET_NONE;
    if (HAL_ADC_ConfigChannel(&pot_adc, &channel) != HAL_OK) {
        board_error();
    }

    /* Étalonnage (décalage et linéarité), ADC désactivé */
    if (HAL_ADCEx_Calibration_Start(&pot_adc, ADC_CALIB_OFFSET_LINEARITY, ADC_SINGLE_ENDED) != HAL_OK) {
        board_error();
    }
}

/* TIM3 : débordement toutes les POT_PERIOD_MS, signalé sur TRGO (MMS = mise à jour). */
static void pot_timer_init(void)
{
    __HAL_RCC_TIM3_CLK_ENABLE();
    TIM3->CR1 = 0U;
    TIM3->PSC = (apb1_timer_clock_hz() / 10000U) - 1U; /* compteur à 10 kHz */
    TIM3->ARR = (POT_PERIOD_MS * 10U) - 1U;
    TIM3->CR2 = TIM_CR2_MMS_1;                          /* TRGO sur débordement */
    TIM3->EGR = TIM_EGR_UG;
    TIM3->SR  = 0U;
}

/* Lance la chaîne : ADC en attente de déclenchement, interruption EOC, puis TIM3. */
static void pot_start(void)
{
    pot_adc_init();
    pot_timer_init();

    HAL_NVIC_SetPriority(ADC_IRQn, IRQ_PRIORITY_KERNEL, 0U);
    HAL_NVIC_EnableIRQ(ADC_IRQn);
    if (HAL_ADC_Start_IT(&pot_adc) != HAL_OK) { /* active EOC et attend TRGO */
        board_error();
    }
    TIM3->CR1 = TIM_CR1_CEN;
}

/* Interruption ADC1/ADC2 : ranger la valeur, prévenir le contrôleur si elle a bougé. */
void ADC_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;

    if ((ADC1->ISR & ADC_ISR_EOC) != 0U) {
        uint32_t value = ADC1->DR; /* la lecture efface EOC */
        pot_value = value;
        pot_count++;
        if (pot_count == 1U) {
            pot_notified = value;
            /* Depuis une interruption, le noyau confie la pose du bit à sa tâche "Tmr Svc". */
            xEventGroupSetBitsFromISR(system_events, EVT_POT_READY, &woken);
        }

        uint32_t delta = (value > pot_notified) ? (value - pot_notified) : (pot_notified - value);
        if (delta >= POT_HYSTERESIS) {
            pot_notified = value;
            xTaskNotifyFromISR(controller_handle, NOTIFY_POT, eSetBits, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}

/* ===== 5. Joystick ========================================================== */
/* Joystick B4 -> MFX -> PI8 (EXTI8) et I2C1 (voir common/board/joystick.c).
 *   1. appui : le MFX lève PI8 -> interruption EXTI9_5 -> NOTIFY_JOY au contrôleur ;
 *   2. le contrôleur lit et acquitte les appuis (I2C), les met de côté et (re)lance la
 *      minuterie anti-rebond ;
 *   3. à l'échéance, la minuterie pose NOTIFY_JOY_STABLE ; le contrôleur relit le joystick
 *      et ne garde que les directions encore appuyées ;
 *   4. le contrôleur modifie le modèle et notifie le clignoteur :
 *      centre : marche/arrêt ; gauche/droite : LED ; haut/bas : vitesse ;
 *   5. direction maintenue : la minuterie de répétition pose NOTIFY_JOY_REPEAT, le contrôleur
 *      relit le joystick et répète l'action, jusqu'au relâchement (ou à la limite de vitesse). */

#define JOY_DEBOUNCE_MS      30U
#define JOY_REPEAT_DELAY_MS  400U /* avant la première répétition */
#define JOY_REPEAT_MS        150U /* entre deux répétitions */
#define JOY_REPEATABLE       (JOYSTICK_UP | JOYSTICK_DOWN | JOYSTICK_LEFT | JOYSTICK_RIGHT)
#define JOY_INIT_ATTEMPTS    5U
#define JOY_INIT_RETRY_MS    20U

#define JOY_DIRECTIONS       5U

static const struct {
    uint32_t bit;
    const char *name;
} joy_directions[JOY_DIRECTIONS] = {
    {JOYSTICK_SEL, "appui"},
    {JOYSTICK_UP, "haut"},
    {JOYSTICK_DOWN, "bas"},
    {JOYSTICK_LEFT, "gauche"},
    {JOYSTICK_RIGHT, "droite"},
};

static TimerHandle_t joy_timer;
static TimerHandle_t joy_repeat_timer;
static uint32_t joy_held;                 /* direction à répéter (contrôleur seulement) */
static uint32_t joy_candidates;           /* appuis à confirmer (contrôleur seulement) */
static volatile uint32_t joy_irq_count;   /* interruptions EXTI8 */
static uint32_t joy_press_count;          /* appuis confirmés */
static uint32_t joy_error_count;          /* erreurs I2C */
static uint32_t joy_reject_count[JOY_DIRECTIONS]; /* relâchés avant la fin de l'anti-rebond */
static uint32_t joy_sel_ignored_count;    /* centre enfoncé avec une direction */

/* Minuterie anti-rebond (exécutée par la tâche "Tmr Svc"). */
static void joy_timer_callback(TimerHandle_t timer)
{
    (void)timer;
    xTaskNotify(controller_handle, NOTIFY_JOY_STABLE, eSetBits);
}

static void joy_repeat_callback(TimerHandle_t timer)
{
    (void)timer;
    xTaskNotify(controller_handle, NOTIFY_JOY_REPEAT, eSetBits);
}

void EXTI9_5_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;

    if (__HAL_GPIO_EXTI_GET_IT(JOYSTICK_IRQ_PIN) != 0U) {
        __HAL_GPIO_EXTI_CLEAR_IT(JOYSTICK_IRQ_PIN);
        joy_irq_count++;
        xTaskNotifyFromISR(controller_handle, NOTIFY_JOY, eSetBits, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

/* Cherche le MFX puis active l'interruption. Sans MFX, l'application continue sans joystick. */
static void joy_start(void)
{
    GPIO_InitTypeDef gpio = {0};
    unsigned attempt = 1U;

    joy_timer = xTimerCreate("joystick", pdMS_TO_TICKS(JOY_DEBOUNCE_MS), pdFALSE, NULL,
                             joy_timer_callback);
    joy_repeat_timer = xTimerCreate("repetition", pdMS_TO_TICKS(JOY_REPEAT_DELAY_MS), pdFALSE,
                                    NULL, joy_repeat_callback);
    if (joy_timer == NULL || joy_repeat_timer == NULL) {
        board_error();
    }

    while (joystick_init() != 0) {
        if (attempt++ >= JOY_INIT_ATTEMPTS) {
            printf("Joystick absent (le MFX ne repond pas)\n");
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(JOY_INIT_RETRY_MS));
    }

    __HAL_RCC_GPIOI_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE(); /* sélection du port de la ligne EXTI8 */
    gpio.Pin  = JOYSTICK_IRQ_PIN;
    gpio.Mode = GPIO_MODE_IT_RISING;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(JOYSTICK_IRQ_PORT, &gpio);

    __HAL_GPIO_EXTI_CLEAR_IT(JOYSTICK_IRQ_PIN);
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, IRQ_PRIORITY_KERNEL, 0U);
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
    printf("Joystick pret (MFX 0x%02lX)\n", (unsigned long)joystick_address());
}

/* NOTIFY_JOY : lit et acquitte les appuis, lance l'anti-rebond. Rend 1 s'il est relancé. */
static int joy_handle_irq(void)
{
    uint32_t events;

    if (joystick_take_events(&events) != 0) {
        joy_error_count++;
    }
    if (events == 0U) {
        return 0;
    }
    joy_candidates |= events;
    xTimerReset(joy_timer, 0U);
    return 1;
}

/* NOTIFY_JOY_STABLE : directions encore appuyées après l'anti-rebond. Pousser le joystick
 * peut enfoncer le centre : il est ignoré tant qu'une direction est appuyée, même depuis
 * longtemps. */
static uint32_t joy_confirmed_presses(void)
{
    uint32_t candidates = joy_candidates;
    uint32_t pressed;

    joy_candidates = 0U;
    if (joystick_read(&pressed) != 0) {
        joy_error_count++;
        return 0U;
    }
    for (unsigned i = 0; i < JOY_DIRECTIONS; i++) {
        if ((candidates & ~pressed & joy_directions[i].bit) != 0U) {
            joy_reject_count[i]++;
        }
    }

    uint32_t presses = candidates & pressed;
    if ((presses & JOYSTICK_SEL) != 0U && (pressed & ~JOYSTICK_SEL) != 0U) {
        presses &= ~JOYSTICK_SEL;
        joy_sel_ignored_count++;
    }
    return presses;
}

/* Applique les appuis au modèle. */
static void joy_apply(uint32_t presses)
{
    uint32_t half = model.half_period_ms;

    if ((presses & JOYSTICK_SEL) != 0U) {
        model_set_running(!model.running);
    }
    /* Sur la carte, de gauche à droite : LD4, LD3, LD2, LD1 */
    if ((presses & JOYSTICK_LEFT) != 0U) {
        model_set_color((model.color + 1U) % LED_COUNT);
    }
    if ((presses & JOYSTICK_RIGHT) != 0U) {
        model_set_color((model.color + LED_COUNT - 1U) % LED_COUNT);
    }
    if ((presses & JOYSTICK_UP) != 0U && half > HALF_PERIOD_MIN_MS) {
        model_set_half_period(half - HALF_PERIOD_STEP_MS); /* plus rapide */
    }
    if ((presses & JOYSTICK_DOWN) != 0U && half < HALF_PERIOD_MAX_MS) {
        model_set_half_period(half + HALF_PERIOD_STEP_MS); /* plus lent */
    }
}

/* 1 si l'action peut encore se répéter : vitesse pas encore à sa limite ; les LEDs défilent
 * en boucle. */
static int joy_can_repeat(uint32_t direction)
{
    if (direction == JOYSTICK_UP) {
        return model.half_period_ms > HALF_PERIOD_MIN_MS;
    }
    if (direction == JOYSTICK_DOWN) {
        return model.half_period_ms < HALF_PERIOD_MAX_MS;
    }
    return 1;
}

/* Relance la minuterie de répétition si une répétition reste possible. */
static void joy_repeat_arm(uint32_t delay_ms)
{
    if (joy_can_repeat(joy_held)) {
        xTimerChangePeriod(joy_repeat_timer, pdMS_TO_TICKS(delay_ms), 0U); /* relance aussi */
    } else {
        joy_held = 0U;
    }
}

/* Après un appui confirmé : une direction seule prépare la répétition. */
static void joy_repeat_start(uint32_t presses)
{
    uint32_t direction = presses & JOY_REPEATABLE;

    if (direction != 0U && (direction & (direction - 1U)) == 0U) { /* un seul bit */
        joy_held = direction;
        joy_repeat_arm(JOY_REPEAT_DELAY_MS);
    }
}

/* NOTIFY_JOY_REPEAT : direction à répéter si elle est encore appuyée, 0 sinon. */
static uint32_t joy_repeat_check(void)
{
    uint32_t pressed;

    if ((joy_held & joy_candidates) != 0U) {
        return 0U; /* relâchée puis réappuyée : nouvel appui en cours d'anti-rebond */
    }
    if (joystick_read(&pressed) != 0) {
        joy_error_count++;
        pressed = 0U;
    }
    if ((pressed & JOY_REPEATABLE) != joy_held) {
        joy_held = 0U;
    }
    return joy_held;
}

static void joy_print(uint32_t mask)
{
    if (mask == 0U) {
        printf(" aucune");
    }
    for (unsigned i = 0; i < JOY_DIRECTIONS; i++) {
        if ((mask & joy_directions[i].bit) != 0U) {
            printf(" %s", joy_directions[i].name);
        }
    }
}

/* Commande "joy" : état brut, pour vérifier le câblage. */
static void cmd_joy(void)
{
    uint32_t pressed;

    if (joystick_address() == 0U) {
        printf("Joystick absent\n");
        return;
    }
    printf("MFX 0x%02lX, version 0x%04lX, %lu interruptions, %lu appuis, %lu erreurs I2C\n",
           (unsigned long)joystick_address(), (unsigned long)joystick_firmware(),
           (unsigned long)joy_irq_count, (unsigned long)joy_press_count,
           (unsigned long)joy_error_count);
    printf("Rejetes :");
    for (unsigned i = 0; i < JOY_DIRECTIONS; i++) {
        printf(" %s %lu", joy_directions[i].name, (unsigned long)joy_reject_count[i]);
    }
    printf(" ; centre ignore %lu\n", (unsigned long)joy_sel_ignored_count);
    if (joystick_read(&pressed) != 0) {
        joy_error_count++;
        printf("Lecture impossible\n");
        return;
    }
    printf("Directions appuyees (0x%02lX) :", (unsigned long)pressed);
    joy_print(pressed);
    printf("\n");
}

/* Tactile, étape de découverte : le contrôleur cherche la dalle au démarrage. La commande
 * "tactile on" lance une minuterie de 50 ms qui pose NOTIFY_TOUCH ; à chaque fois, le
 * contrôleur lit la dalle et affiche les coordonnées brutes quand elles changent.
 *   minuterie 50 ms -> NOTIFY_TOUCH -> touch_poll() -> touch_read() en I2C -> console */
#define TOUCH_POLL_MS     50U
#define TOUCH_MOVE_MIN    4U    /* déplacement affiché à partir de 4 points */
#define TOUCH_I2C_FIRST   0x10U /* plage balayée par "tactile" si la dalle est absente */
#define TOUCH_I2C_LAST    0xEEU

static TimerHandle_t touch_timer;
static touch_point_t touch_last;
static uint32_t touch_error_count;

static void console_report_touch(const char *what, const touch_point_t *point); /* section 8 */

static void touch_timer_callback(TimerHandle_t timer)
{
    (void)timer;
    xTaskNotify(controller_handle, NOTIFY_TOUCH, eSetBits);
}

/* Cherche la dalle et prépare la minuterie de suivi (arrêtée). */
static void touch_start(void)
{
    touch_timer = xTimerCreate("tactile", pdMS_TO_TICKS(TOUCH_POLL_MS), pdTRUE, NULL,
                               touch_timer_callback);
    if (touch_timer == NULL) {
        board_error();
    }
    if (touch_init() == 0) {
        printf("Tactile : controleur 0x%02lX, identifiant 0x%02lX\n",
               (unsigned long)touch_address(), (unsigned long)touch_chip_id());
    } else {
        printf("Tactile absent (aucune reponse en 0x70 ni 0x54)\n");
    }
}

static uint16_t touch_distance(uint16_t a, uint16_t b)
{
    return (a > b) ? (uint16_t)(a - b) : (uint16_t)(b - a);
}

/* Contrôleur, sur NOTIFY_TOUCH : affiche l'appui, le déplacement et le relâchement. */
static void touch_poll(void)
{
    touch_point_t point;

    if (touch_read(&point) != 0) {
        touch_error_count++;
        return;
    }
    if (point.pressed && !touch_last.pressed) {
        console_report_touch("appui", &point);
    } else if (point.pressed && (touch_distance(point.x, touch_last.x) >= TOUCH_MOVE_MIN ||
                                 touch_distance(point.y, touch_last.y) >= TOUCH_MOVE_MIN)) {
        console_report_touch("deplacement", &point);
    } else if (!point.pressed && touch_last.pressed) {
        console_report_touch("relache", NULL);
    } else {
        return; /* rien de nouveau : la position de référence ne change pas */
    }
    touch_last = point;
}

/* Liste les circuits qui répondent sur I2C1 (adresses sur 8 bits). */
static void touch_scan_bus(void)
{
    printf("Circuits sur I2C1 :");
    for (unsigned address = TOUCH_I2C_FIRST; address <= TOUCH_I2C_LAST; address += 2U) {
        if (i2c_bus_probe((uint8_t)address) == 0) {
            printf(" 0x%02X", address);
        }
    }
    printf("\n");
}

/* Commande "tactile [on|off]" */
static void cmd_touch(const char *arg)
{
    touch_point_t point;

    if (arg == NULL) {
        if (touch_address() == 0U && touch_init() != 0) {
            printf("Tactile absent\n");
            touch_scan_bus();
            return;
        }
        printf("Controleur 0x%02lX, identifiant 0x%02lX, %lu erreurs I2C, suivi %s\n",
               (unsigned long)touch_address(), (unsigned long)touch_chip_id(),
               (unsigned long)touch_error_count,
               (xTimerIsTimerActive(touch_timer) != pdFALSE) ? "en marche" : "arrete");
        if (touch_read(&point) != 0) {
            touch_error_count++;
            printf("Lecture impossible\n");
        } else if (point.pressed) {
            printf("Doigt pose : x=%u y=%u (%u doigt%s)\n", point.x, point.y, point.count,
                   (point.count > 1U) ? "s" : "");
        } else {
            printf("Aucun doigt pose\n");
        }
    } else if (strcmp(arg, "on") == 0) {
        if (touch_address() == 0U) {
            printf("Tactile absent\n");
            return;
        }
        touch_last.pressed = 0U;
        xTimerStart(touch_timer, 0);
        printf("Suivi du tactile en marche : touchez l'ecran (tactile off pour arreter)\n");
    } else if (strcmp(arg, "off") == 0) {
        xTimerStop(touch_timer, 0);
        printf("Suivi du tactile arrete\n");
    } else {
        printf("Usage : tactile [on|off]\n");
    }
}

/* ===== 6. Sous-tâche son (vue) ============================================== */
/* Même principe que le clignoteur : elle lit le modèle et dort jusqu'à un événement.
 *   SOUND_CHANGED      contrôleur (modèle modifié : marche/arrêt, volume)
 *   SOUND_HALF_PLAYED  interruption DMA (première moitié du tampon jouée)
 *   SOUND_FULL_PLAYED  interruption DMA (seconde moitié du tampon jouée)
 *   SOUND_PROBE        contrôleur (lire le codec)
 * Le DMA joue le tampon en boucle ; la tâche remplit la moitié qui vient d'être jouée pendant
 * que l'autre passe. Les deux moitiés signalées ensemble : la tâche est en retard.
 * À l'arrêt, DMA arrêté et attente sans délai : aucun réveil jusqu'au prochain ordre.
 * Seule à parler au codec (I2C1, sous mutex). Elle n'écrit pas sur la console : elle pose
 * NOTIFY_SOUND et le contrôleur affiche. Sans codec, l'application continue. */

#define SOUND_PRIORITY       (tskIDLE_PRIORITY + 3U) /* au-dessus du contrôleur */
#define SOUND_STACK_WORDS    512U

#define SOUND_CHANGED        (1UL << 0)
#define SOUND_HALF_PLAYED    (1UL << 1)
#define SOUND_FULL_PLAYED    (1UL << 2)
#define SOUND_PROBE          (1UL << 3)
#define SOUND_ALL            (SOUND_CHANGED | SOUND_HALF_PLAYED | SOUND_FULL_PLAYED | SOUND_PROBE)

#define SOUND_HALF_FRAMES    480U  /* 10 ms par moitié, 100 réveils par seconde */
#define SOUND_HALF_SAMPLES   (2U * SOUND_HALF_FRAMES)
#define SOUND_AMPLITUDE_MAX  16384U /* -6 dB */
#define SOUND_FADE_STEP      4     /* volume modifié progressivement, sans claquement */
#define SOUND_SILENT_HALVES  3U    /* moitiés muettes jouées avant l'arrêt du DMA */

static EventGroupHandle_t sound_events;
static int16_t sound_buffer[2U * SOUND_HALF_SAMPLES] AUDIO_DMA_BUFFER;

/* État affiché par le contrôleur, écrit par la tâche son. */
static volatile uint32_t sound_codec_ready;
static volatile uint32_t sound_playing;
static volatile uint32_t sound_failed;       /* dernier démarrage en échec */
static volatile uint32_t sound_refill_count; /* moitiés remplies */
static volatile uint32_t sound_late_count;   /* retards */

static int32_t sound_amplitude;
static uint32_t sound_silent_halves;

/* Interruption DMA : le noyau confie la pose du bit à sa tâche "Tmr Svc". */
void audio_out_half_played(uint32_t half)
{
    BaseType_t woken = pdFALSE;

    xEventGroupSetBitsFromISR(sound_events, (half == 0U) ? SOUND_HALF_PLAYED : SOUND_FULL_PLAYED,
                              &woken);
    portYIELD_FROM_ISR(woken);
}

/* Contrôleur : prévient la tâche son. */
static void sound_notify(EventBits_t event)
{
    xEventGroupSetBits(sound_events, event);
}

/* Remplit une moitié du tampon avec la mélodie, au volume du modèle (canaux identiques). */
static void sound_fill(int16_t *out)
{
    int32_t target = 0;

    if (sound_model.on) { /* multiple de SOUND_FADE_STEP, pour être atteint exactement */
        target = (int32_t)(((uint32_t)SOUND_AMPLITUDE_MAX * sound_model.volume) / SOUND_VOLUME_MAX);
        target -= target % SOUND_FADE_STEP;
    }

    sound_silent_halves = (!sound_model.on && sound_amplitude == 0) ? sound_silent_halves + 1U : 0U;
    for (unsigned i = 0; i < SOUND_HALF_FRAMES; i++) {
        if (sound_amplitude < target) {
            sound_amplitude += SOUND_FADE_STEP;
        } else if (sound_amplitude > target) {
            sound_amplitude -= SOUND_FADE_STEP;
        }
        out[2U * i] = out[2U * i + 1U] = (int16_t)((melody_next() * sound_amplitude) >> 15);
    }
    sound_refill_count++;
}

/* Démarre le son : d'abord le SAI (silence), qui donne son horloge au codec, puis le codec.
 * Le volume monte ensuite au fil des remplissages. */
static int sound_play(void)
{
    static uint32_t out_ready;
    static uint32_t codec_started;

    if (!sound_codec_ready) {
        return -1;
    }
    if (!out_ready) {
        if (audio_out_init(IRQ_PRIORITY_KERNEL) != 0) {
            return -1;
        }
        out_ready = 1U;
    }
    memset(sound_buffer, 0, sizeof(sound_buffer));
    if (audio_out_start(sound_buffer, 2U * SOUND_HALF_SAMPLES) != 0) {
        return -1;
    }
    if (!codec_started && audio_codec_start() == 0) {
        codec_started = 1U;
    }
    if (!codec_started || audio_codec_mute(0) != 0) {
        audio_out_stop();
        return -1;
    }
    melody_restart();
    sound_amplitude = 0;
    sound_silent_halves = 0U;
    xEventGroupClearBits(sound_events, SOUND_HALF_PLAYED | SOUND_FULL_PLAYED);
    return 0;
}

static void sound_task(void *arg)
{
    (void)arg;

    melody_init(AUDIO_OUT_RATE_HZ);
    sound_codec_ready = (audio_codec_detect() == 0);
    xTaskNotify(controller_handle, NOTIFY_SOUND, eSetBits);

    for (;;) {
        EventBits_t events = xEventGroupWaitBits(sound_events, SOUND_ALL,
                                                 pdTRUE,  /* bits remis à zéro */
                                                 pdFALSE, /* un seul bit suffit (OU) */
                                                 portMAX_DELAY);

        if ((events & SOUND_PROBE) != 0U) {
            sound_codec_ready = (audio_codec_detect() == 0);
            xTaskNotify(controller_handle, NOTIFY_SOUND, eSetBits);
        }
        if ((events & SOUND_CHANGED) != 0U && sound_model.on && !sound_playing) {
            /* Arrêt et volume : pris en compte par sound_fill() au remplissage suivant */
            sound_playing = (sound_play() == 0);
            sound_failed = !sound_playing;
            xTaskNotify(controller_handle, NOTIFY_SOUND, eSetBits);
            continue; /* remplissages signalés pendant le démarrage : ignorés */
        }
        if (!sound_playing) {
            continue;
        }

        if ((events & (SOUND_HALF_PLAYED | SOUND_FULL_PLAYED)) ==
            (SOUND_HALF_PLAYED | SOUND_FULL_PLAYED)) {
            sound_late_count++;
        }
        if ((events & SOUND_HALF_PLAYED) != 0U) {
            sound_fill(&sound_buffer[0]);
        }
        if ((events & SOUND_FULL_PLAYED) != 0U) {
            sound_fill(&sound_buffer[SOUND_HALF_SAMPLES]);
        }
        if (sound_silent_halves >= SOUND_SILENT_HALVES) {
            audio_codec_mute(1);
            audio_out_stop();
            sound_playing = 0U;
            if (sound_model.on) {
                sound_notify(SOUND_CHANGED); /* "son on" reçu pendant l'arrêt */
            }
            xTaskNotify(controller_handle, NOTIFY_SOUND, eSetBits);
        }
    }
}

/* Contrôleur : position du potentiomètre -> volume. Au carré, car l'oreille perçoit le son de
 * façon logarithmique. */
static uint32_t pot_to_volume(uint32_t value)
{
    uint32_t v = (value * SOUND_VOLUME_MAX) / POT_MAX;

    return (v * v) / SOUND_VOLUME_MAX;
}

/* Contrôleur, sur NOTIFY_POT : volume, et arrêt en butée basse. */
static void sound_apply_pot(void)
{
    uint32_t value = pot_value;

    sound_model.volume = pot_to_volume(value);
    sound_model.on = (value >= POT_OFF);
    sound_notify(SOUND_CHANGED);
}

/* Contrôleur : position du potentiomètre, pour l'écran. */
static void pot_model_update(void)
{
    pot_model = (pot_value * 100U + POT_MAX / 2U) / POT_MAX;
    ui_changed();
}

/* Contrôleur : lance la tâche son (bus I2C1 déjà configuré par joy_start). */
static void sound_start(void)
{
    if (xTaskCreate(sound_task, "son", SOUND_STACK_WORDS, NULL, SOUND_PRIORITY, NULL) != pdPASS) {
        board_error();
    }
}

/* ===== 7. Sous-tâche écran (vue) ============================================ */
/* Même priorité que le clignoteur : un test long ne gêne ni le contrôleur ni le son. Comme la
 * tâche son, elle n'écrit pas sur la console : elle pose NOTIFY_DISPLAY et le contrôleur affiche.
 *   1. démarrage : configure la SDRAM, puis l'écran, puis LVGL ;
 *   2. interface affichée : fait travailler LVGL (ui_process), puis dort jusqu'au prochain
 *      travail de LVGL ou jusqu'à un ordre du contrôleur ;
 *   3. image fixe affichée : attend sans délai un ordre du contrôleur.
 *      UI_CHANGED : relit le modèle et met l'interface à jour ;
 *      LCD_CHANGED : redessine l'image du modèle ; le LTDC la relit tout seul en continu ;
 *      SDRAM_TEST : teste la SDRAM (image brouillée), puis redessine. */

#define DISPLAY_PRIORITY     (tskIDLE_PRIORITY + 1U)
#define DISPLAY_WAIT_MAX_MS  500U
#define DISPLAY_STACK_WORDS  2048U /* LVGL */

/* État affiché par le contrôleur, écrit par la tâche écran avant NOTIFY_DISPLAY. */
static volatile uint32_t sdram_ready;
static volatile uint32_t sdram_test_ms; /* 0 : aucun test fait */
static sdram_report_t sdram_report;
static volatile lcd_status_t lcd_status;
static volatile uint32_t ui_ready;
static ui_stats_t ui_stats;

static const char *const picture_names[PICTURE_COUNT] = {
    [PICTURE_BLACK] = "noir",
    [PICTURE_RED]   = "rouge",
    [PICTURE_GREEN] = "vert",
    [PICTURE_BLUE]  = "bleu",
    [PICTURE_WHITE] = "blanc",
    [PICTURE_BARS]  = "bandes",
    [PICTURE_TARGETS] = "mire",
    [PICTURE_LVGL]  = "lvgl",
};

static void display_draw(void)
{
    static const uint16_t colors[PICTURE_COUNT] = {
        [PICTURE_BLACK] = LCD_BLACK,
        [PICTURE_RED]   = LCD_RED,
        [PICTURE_GREEN] = LCD_GREEN,
        [PICTURE_BLUE]  = LCD_BLUE,
        [PICTURE_WHITE] = LCD_WHITE,
    };
    picture_t picture = display_model;

    if (picture == PICTURE_LVGL) {
        ui_refresh();
    } else if (picture == PICTURE_BARS) {
        lcd_bars();
    } else if (picture == PICTURE_TARGETS) {
        lcd_targets();
    } else {
        lcd_fill(colors[picture]);
    }
}

/* Copie du modèle vers l'interface */
static void display_update(void)
{
    static const uint32_t rgb[LED_COUNT] = {
        [LED_GREEN]  = 0x23C55E,
        [LED_ORANGE] = 0xF59E0B,
        [LED_RED]    = 0xEF4444,
        [LED_BLUE]   = 0x3B82F6,
    };
    led_t color = model.color;
    ui_state_t state = {
        .led_name       = leds_name(color),
        .led_rgb        = rgb[color],
        .led_running    = model.running,
        .half_period_ms = model.half_period_ms,
        .sound_playing  = sound_playing,
        .sound_volume   = (sound_model.volume * 100U) / SOUND_VOLUME_MAX,
        .pot_percent    = pot_model,
    };

    ui_update(&state);
}

/* LVGL travaille si elle est prête et affichée ; rend l'attente avant le prochain travail. */
static TickType_t display_work(void)
{
    if (!ui_ready || display_model != PICTURE_LVGL) {
        return portMAX_DELAY;
    }
    uint32_t wait_ms = ui_process();
    return pdMS_TO_TICKS((wait_ms < DISPLAY_WAIT_MAX_MS) ? wait_ms : DISPLAY_WAIT_MAX_MS);
}

static void display_task(void *arg)
{
    (void)arg;

    sdram_ready = (sdram_init() == 0);
    lcd_status = sdram_ready ? lcd_init() : LCD_ERROR_DSI;
    if (lcd_status == LCD_OK) {
        ui_ready = (ui_init(APP_VERSION) == 0);
        if (ui_ready) {
            display_update();
        } else {
            lcd_bars();
        }
    }
    xTaskNotify(controller_handle, NOTIFY_DISPLAY, eSetBits);
    for (;;) {
        uint32_t events = 0;

        if (xTaskNotifyWait(0U, UINT32_MAX, &events, display_work()) != pdTRUE) {
            continue; /* LVGL a du travail */
        }
        if ((events & NOTIFY_UI_CHANGED) != 0U && ui_ready) {
            display_update();
        }
        if ((events & (NOTIFY_LCD_CHANGED | NOTIFY_SDRAM_TEST)) == 0U) {
            continue;
        }
        if ((events & NOTIFY_SDRAM_TEST) != 0U && sdram_ready) {
            TickType_t start = xTaskGetTickCount();
            sdram_test(&sdram_report);
            sdram_test_ms = (uint32_t)(xTaskGetTickCount() - start) * portTICK_PERIOD_MS + 1U;
        }
        if (lcd_status == LCD_OK && (ui_ready || display_model != PICTURE_LVGL)) {
            display_draw();
        }
        if (ui_ready) {
            ui_get_stats(&ui_stats);
        }
        xTaskNotify(controller_handle, NOTIFY_DISPLAY, eSetBits);
    }
}

/* Contrôleur : lance la tâche écran. */
static void display_start(void)
{
    if (xTaskCreate(display_task, "ecran", DISPLAY_STACK_WORDS, NULL, DISPLAY_PRIORITY,
                    &display_handle) != pdPASS) {
        board_error();
    }
}

/* ===== 7 bis. Sous-tâche stockage (carte microSD) ============================ */
/* Seule tâche qui touche la carte SD (common/board/sd.c) : une écriture peut la tenir occupée
 * jusqu'à 250 ms par bloc, le contrôleur ne doit jamais l'attendre. Priorité basse ; comme la
 * tâche écran, elle n'écrit pas sur la console.
 *   1. le contrôleur vérifie qu'elle est libre et pose SD_INFO ou SD_TEST ;
 *   2. elle détecte la carte (MFX GPIO15), l'initialise, puis :
 *      SD_INFO : lit le bloc 0 (table des partitions) ;
 *      SD_TEST : sauvegarde les 64 derniers blocs, y écrit un motif, relit et compare,
 *                remet le contenu d'origine et le vérifie ;
 *   3. elle remplit storage_report et pose NOTIFY_STORAGE ; le contrôleur affiche. */

#define STORAGE_PRIORITY     (tskIDLE_PRIORITY + 1U)
#define STORAGE_STACK_WORDS  512U
#define STORAGE_TEST_BLOCKS  64U
#define STORAGE_TEST_BYTES   (STORAGE_TEST_BLOCKS * SD_BLOCK_SIZE)
#define STORAGE_READY_MS     2000U /* fin d'écriture attendue au plus */

/* Étapes du test, pour dire où il a échoué */
typedef enum {
    TEST_DONE,
    TEST_SAVE,
    TEST_WRITE,
    TEST_READ,
    TEST_RESTORE,
    TEST_VERIFY,
} storage_step_t;

/* Compte rendu, écrit par la tâche stockage avant NOTIFY_STORAGE, lu par le contrôleur. */
typedef struct {
    uint32_t request;          /* NOTIFY_SD_INFO ou NOTIFY_SD_TEST */
    int present;               /* 1 : carte en place, 0 : absente, -1 : MFX illisible */
    uint32_t opened;           /* 1 : carte initialisée */
    uint32_t hal_error;        /* code HAL du dernier échec */
    sd_info_t info;
    /* SD_INFO */
    uint32_t block0_read;      /* 1 : bloc 0 lu */
    uint32_t block0_us;
    uint32_t signature_ok;     /* 1 : signature 55 AA présente */
    uint8_t partition_type;
    uint32_t partition_first;
    /* SD_TEST */
    storage_step_t failed;     /* TEST_DONE : test complet */
    uint32_t number;           /* numéro du test depuis le démarrage */
    uint32_t first_block;
    uint32_t write_us;
    uint32_t read_us;
    uint32_t restore_us;
    uint32_t diff_bytes;       /* octets relus différents du motif */
    uint32_t restore_diff;     /* octets différents du contenu d'origine après remise */
} storage_report_t;

static storage_report_t storage_report;
static volatile uint32_t storage_busy; /* 1 : demande en cours, posé par le contrôleur */

/* Tampons du test en SRAM AXI : 3 x 32 Ko, accédés par le processeur seul (pas de DMA) */
static uint8_t sd_saved[STORAGE_TEST_BYTES] __attribute__((section(".axi_buffer"), aligned(32)));
static uint8_t sd_pattern[STORAGE_TEST_BYTES] __attribute__((section(".axi_buffer"), aligned(32)));
static uint8_t sd_readback[STORAGE_TEST_BYTES] __attribute__((section(".axi_buffer"), aligned(32)));

/* Compteur de cycles du Cortex-M7 (DWT) : durées à la microseconde */
static void cycle_counter_start(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55U; /* déverrouille le DWT sur le Cortex-M7 */
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static uint32_t cycles_to_us(uint32_t cycles)
{
    return cycles / (SystemCoreClock / 1000000U);
}

/* Attend la fin de l'écriture en laissant la main aux tâches de même priorité. */
static int storage_wait_ready(void)
{
    TickType_t start = xTaskGetTickCount();

    while (!sd_ready()) {
        if ((xTaskGetTickCount() - start) >= pdMS_TO_TICKS(STORAGE_READY_MS)) {
            return -1;
        }
        taskYIELD();
    }
    return 0;
}

/* Écrit puis attend la fin ; rend la durée en µs, ou 0 en cas d'échec. */
static uint32_t storage_write(const uint8_t *data, uint32_t block)
{
    uint32_t start = DWT->CYCCNT;

    if (sd_write(data, block, STORAGE_TEST_BLOCKS) != 0 || storage_wait_ready() != 0) {
        return 0U;
    }
    return cycles_to_us(DWT->CYCCNT - start) + 1U;
}

/* Relit les blocs de test ; rend la durée en µs, ou 0 en cas d'échec. */
static uint32_t storage_read(uint8_t *data, uint32_t block)
{
    uint32_t start = DWT->CYCCNT;

    if (sd_read(data, block, STORAGE_TEST_BLOCKS) != 0) {
        return 0U;
    }
    return cycles_to_us(DWT->CYCCNT - start) + 1U;
}

static uint32_t count_differences(const uint8_t *a, const uint8_t *b, uint32_t length)
{
    uint32_t differences = 0;

    for (uint32_t i = 0; i < length; i++) {
        differences += (a[i] != b[i]);
    }
    return differences;
}

/* Motif propre à chaque bloc et à chaque test : un bloc écrit au mauvais endroit ou resté
 * d'un test précédent se voit à la comparaison. */
static void storage_fill_pattern(uint32_t first_block, uint32_t number)
{
    uint32_t *words = (uint32_t *)sd_pattern;

    for (uint32_t i = 0; i < STORAGE_TEST_BYTES / 4U; i++) {
        uint32_t block = first_block + (i / (SD_BLOCK_SIZE / 4U));
        words[i] = (block << 8) ^ (i * 0x9E3779B1U) ^ number;
    }
}

static void storage_test(storage_report_t *report)
{
    static uint32_t test_count;
    uint32_t first = report->info.block_count - STORAGE_TEST_BLOCKS;

    report->number = ++test_count;
    report->first_block = first;
    if (storage_read(sd_saved, first) == 0U) {
        report->failed = TEST_SAVE; /* rien n'a été écrit */
        return;
    }
    storage_fill_pattern(first, report->number);
    report->write_us = storage_write(sd_pattern, first);
    if (report->write_us == 0U) {
        report->failed = TEST_WRITE;
    } else {
        memset(sd_readback, 0, sizeof(sd_readback));
        report->read_us = storage_read(sd_readback, first);
        if (report->read_us == 0U) {
            report->failed = TEST_READ;
        } else {
            report->diff_bytes = count_differences(sd_pattern, sd_readback, STORAGE_TEST_BYTES);
        }
    }
    /* Remise du contenu d'origine, même si une étape a échoué après l'écriture */
    report->restore_us = storage_write(sd_saved, first);
    if (report->restore_us == 0U) {
        report->failed = TEST_RESTORE;
        return;
    }
    memset(sd_readback, 0, sizeof(sd_readback));
    if (storage_read(sd_readback, first) == 0U) {
        report->failed = TEST_VERIFY;
        return;
    }
    report->restore_diff = count_differences(sd_saved, sd_readback, STORAGE_TEST_BYTES);
}

/* Lit le bloc 0 et la première entrée de la table des partitions (MBR). */
static void storage_read_block0(storage_report_t *report)
{
    uint32_t start = DWT->CYCCNT;
    const uint8_t *entry = &sd_readback[446];

    if (sd_read(sd_readback, 0U, 1U) != 0) {
        return;
    }
    report->block0_us = cycles_to_us(DWT->CYCCNT - start) + 1U;
    report->block0_read = 1U;
    report->signature_ok = (sd_readback[510] == 0x55U && sd_readback[511] == 0xAAU);
    report->partition_type = entry[4];
    report->partition_first = (uint32_t)entry[8] | ((uint32_t)entry[9] << 8) |
                              ((uint32_t)entry[10] << 16) | ((uint32_t)entry[11] << 24);
}

static void storage_task(void *arg)
{
    (void)arg;
    cycle_counter_start();

    for (;;) {
        uint32_t events = 0;
        storage_report_t *report = &storage_report;

        (void)xTaskNotifyWait(0U, UINT32_MAX, &events, portMAX_DELAY);
        memset(report, 0, sizeof(*report));
        report->request = ((events & NOTIFY_SD_TEST) != 0U) ? NOTIFY_SD_TEST : NOTIFY_SD_INFO;
        report->present = sd_present();
        if (report->present == 1) {
            report->opened = (sd_open(&report->info) == 0);
            if (report->opened && report->request == NOTIFY_SD_TEST) {
                storage_test(report);
            } else if (report->opened) {
                storage_read_block0(report);
            }
            report->hal_error = sd_error();
        }
        storage_busy = 0U;
        xTaskNotify(controller_handle, NOTIFY_STORAGE, eSetBits);
    }
}

/* Contrôleur, après joy_start() : broches du MFX, présence de la carte, lancement de la tâche. */
static void storage_start(void)
{
    if (sd_setup() != 0) {
        printf("Carte SD : MFX absent, detection impossible\n");
    } else {
        int present = sd_present();
        printf("Carte SD : %s\n", (present == 1) ? "en place" :
                                  (present == 0) ? "absente" : "detection illisible");
    }
    if (xTaskCreate(storage_task, "stockage", STORAGE_STACK_WORDS, NULL, STORAGE_PRIORITY,
                    &storage_handle) != pdPASS) {
        board_error();
    }
}

/* Commande "sd [test]" : transmet la demande à la tâche stockage. */
static void cmd_sd(const char *arg)
{
    uint32_t request;

    if (arg == NULL) {
        request = NOTIFY_SD_INFO;
    } else if (strcmp(arg, "test") == 0) {
        request = NOTIFY_SD_TEST;
    } else {
        printf("Usage : sd [test]\n");
        return;
    }
    if (storage_busy) {
        printf("Carte SD occupee : attendre la fin de la demande en cours\n");
        return;
    }
    storage_busy = 1U;
    if (request == NOTIFY_SD_TEST) {
        printf("Test de la carte SD en cours (%u derniers blocs)\n", STORAGE_TEST_BLOCKS);
    }
    xTaskNotify(storage_handle, request, eSetBits); /* réponse par NOTIFY_STORAGE */
}

/* ===== 8. Console =========================================================== */
/* USART1 configurée par console_init() (common/board/console.c), 115200 bauds.
 * Interruption : caractère reçu -> tampon circulaire -> bit NOTIFY_UART au contrôleur.
 * Contrôleur : écho, effacement arrière, exécution de la ligne sur Entrée. */

#define RX_BUFFER_SIZE       64U  /* puissance de 2 */
#define LINE_MAX_LEN         64U

/* Écrit par l'interruption (head), lu par le contrôleur seul (tail). */
static volatile uint8_t rx_buffer[RX_BUFFER_SIZE];
static volatile uint32_t rx_head;
static volatile uint32_t rx_tail;

static void console_rx_start(void)
{
    USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    USART1->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    HAL_NVIC_SetPriority(USART1_IRQn, IRQ_PRIORITY_KERNEL, 0U);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}

void USART1_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;
    uint32_t isr = USART1->ISR;

    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0U) {
        USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    }
    if ((isr & USART_ISR_RXNE_RXFNE) != 0U) {
        uint8_t c = (uint8_t)USART1->RDR; /* la lecture efface le drapeau */
        uint32_t head = rx_head;
        if ((head - rx_tail) < RX_BUFFER_SIZE) { /* tampon plein : caractère perdu */
            rx_buffer[head % RX_BUFFER_SIZE] = c;
            rx_head = head + 1U;
        }
        xTaskNotifyFromISR(controller_handle, NOTIFY_UART, eSetBits, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

/* Caractère reçu suivant, ou -1 si le tampon est vide. */
static int console_getc(void)
{
    uint32_t tail = rx_tail;

    if (tail == rx_head) {
        return -1;
    }
    int c = rx_buffer[tail % RX_BUFFER_SIZE];
    rx_tail = tail + 1U;
    return c;
}

/* Ligne en cours de saisie */
static char line[LINE_MAX_LEN];
static unsigned line_len;

static void console_execute(char *text)
{
    char *cmd = strtok(text, " ");
    char *arg = strtok(NULL, " ");

    if (cmd == NULL) {
        return;
    }
    if (strcmp(cmd, "help") == 0) {
        printf("Commandes :\n"
               "  help               cette aide\n"
               "  led <couleur>      verte, orange, rouge ou bleue\n"
               "  start | stop       reprend ou arrete le clignotement\n"
               "  status             etat de la LED\n"
               "  pot                valeur du potentiometre\n"
               "  joy                etat du joystick\n"
               "  tactile [on|off]   etat de la dalle tactile, suivi des appuis\n"
               "  sd                 carte microSD : taille, fabricant, bloc 0\n"
               "  sd test            ecrit, relit puis remet les 64 derniers blocs\n"
               "  son                etat du son et du codec\n"
               "  son on | off       joue ou arrete la melodie\n"
               "  sdram              teste la memoire SDRAM\n"
               "  ecran [image]      lvgl, rouge, vert, bleu, blanc, noir, bandes ou mire\n"
               "  clear              efface l'ecran du terminal\n");
    } else if (strcmp(cmd, "led") == 0) {
        led_t color = (arg != NULL) ? leds_find(arg) : LED_COUNT;
        if (color == LED_COUNT) {
            printf("Usage : led verte|orange|rouge|bleue\n");
            return;
        }
        model_set_color(color);
        printf("LED %s\n", leds_name(color));
    } else if (strcmp(cmd, "start") == 0) {
        model_set_running(1U);
        printf("Clignotement en marche\n");
    } else if (strcmp(cmd, "stop") == 0) {
        model_set_running(0U);
        printf("Clignotement arrete\n");
    } else if (strcmp(cmd, "status") == 0) {
        model_print();
    } else if (strcmp(cmd, "pot") == 0) {
        printf("Potentiometre : %lu / %u (%lu conversions)\n",
               (unsigned long)pot_value, POT_MAX, (unsigned long)pot_count);
    } else if (strcmp(cmd, "joy") == 0) {
        cmd_joy();
    } else if (strcmp(cmd, "tactile") == 0) {
        cmd_touch(arg);
    } else if (strcmp(cmd, "sd") == 0) {
        cmd_sd(arg);
    } else if (strcmp(cmd, "son") == 0) {
        if (arg == NULL) {
            sound_notify(SOUND_PROBE); /* réponse par NOTIFY_SOUND */
        } else if (strcmp(arg, "on") == 0 || strcmp(arg, "off") == 0) {
            sound_model.volume = pot_to_volume(pot_value);
            sound_model.on = (strcmp(arg, "on") == 0);
            sound_notify(SOUND_CHANGED);
            printf("Son %s\n", sound_model.on ? "demande" : "arrete");
        } else {
            printf("Usage : son [on|off]\n");
        }
    } else if (strcmp(cmd, "sdram") == 0) {
        printf("Test de la SDRAM en cours\n");
        xTaskNotify(display_handle, NOTIFY_SDRAM_TEST, eSetBits); /* réponse par NOTIFY_DISPLAY */
    } else if (strcmp(cmd, "ecran") == 0) {
        picture_t picture = PICTURE_BLACK;
        while (arg != NULL && picture < PICTURE_COUNT && strcmp(arg, picture_names[picture]) != 0) {
            picture++;
        }
        if (picture == PICTURE_COUNT) {
            printf("Usage : ecran [lvgl|rouge|vert|bleu|blanc|noir|bandes|mire]\n");
            return;
        }
        if (arg != NULL) {
            display_model = picture;
        }
        xTaskNotify(display_handle, NOTIFY_LCD_CHANGED, eSetBits); /* réponse par NOTIFY_DISPLAY */
    } else if (strcmp(cmd, "clear") == 0) {
        printf("\033[2J\033[H"); /* séquences VT100 : effacer l'écran, curseur en haut à gauche */
    } else {
        printf("Commande inconnue : %s (taper help)\n", cmd);
    }
}

/* Traite les caractères reçus : écho, effacement arrière, exécution sur CR ou LF
 * (CR suivi de LF compte pour une seule fin de ligne). */
static void console_process(void)
{
    static int last;
    int c;

    while ((c = console_getc()) >= 0) {
        if (c == '\n' && last == '\r') {
            last = c;
            continue;
        }
        last = c;

        if (c == '\r' || c == '\n') {
            printf("\n");
            line[line_len] = '\0';
            console_execute(line);
            line_len = 0;
            printf("> ");
        } else if (c == '\b' || c == 0x7F) {
            if (line_len > 0U) {
                line_len--;
                printf("\b \b");
            }
        } else if (c >= 0x20 && c < 0x7F && line_len < (LINE_MAX_LEN - 1U)) {
            line[line_len++] = (char)c;
            printf("%c", c);
        }
    }
}

/* Appuis du joystick et état obtenu, affichés sans perdre la ligne en cours de saisie. */
/* Affiche un événement du tactile ; point = NULL pour le relâchement. */
static void console_report_touch(const char *what, const touch_point_t *point)
{
    printf("\r\033[KTactile : %s", what); /* début de ligne, effacée (VT100) */
    if (point != NULL) {
        uint16_t x;
        uint16_t y;

        touch_to_screen(point, &x, &y);
        printf(" ecran x=%u y=%u (brut x=%u y=%u, %u doigt%s)", x, y, point->x, point->y,
               point->count, (point->count > 1U) ? "s" : "");
    }
    printf("\n> %.*s", (int)line_len, line);
}

static void console_report_joy(uint32_t presses, const char *suffix)
{
    printf("\r\033[KJoystick :"); /* début de ligne, effacée (VT100) */
    joy_print(presses);
    printf("%s -> ", suffix);
    model_print();
    printf("> %.*s", (int)line_len, line);
}

/* État du codec et du son, rangé par la tâche son, affiché sans perdre la ligne en cours de saisie. */
static void console_report_sound(void)
{
    printf("\r\033[KCodec audio %s (adresse 0x%02X, identifiant 0x%04X, revision 0x%04X)\n",
           sound_codec_ready ? "pret" : "absent", (unsigned)AUDIO_CODEC_ADDRESS,
           audio_codec_id(), audio_codec_revision());
    printf("Son %s, melodie, volume %lu/%u, %lu remplissages, %lu retards, %lu erreurs DMA, servo 0x%04X\n> %.*s",
           sound_playing ? "en marche" : (sound_failed ? "en echec" : "arrete"),
           (unsigned long)sound_model.volume,
           SOUND_VOLUME_MAX, (unsigned long)sound_refill_count,
           (unsigned long)sound_late_count, (unsigned long)audio_out_errors(),
           audio_codec_dc_servo(), (int)line_len, line);
}

/* État de la SDRAM et de l'écran, rangé par la tâche écran, affiché sans perdre la ligne en cours de saisie. */
static void console_report_display(void)
{
    printf("\r\033[K");
    if (!sdram_ready) {
        printf("SDRAM absente\n");
    } else if (sdram_test_ms == 0U) {
        printf("SDRAM prete (0x%08lX, %lu Mo)\n", (unsigned long)SDRAM_ADDRESS,
               (unsigned long)(SDRAM_SIZE / (1024UL * 1024UL)));
    } else {
        printf("SDRAM : %lu Mo testes, %lu erreurs, %lu ms\n",
               (unsigned long)(SDRAM_SIZE / (1024UL * 1024UL)),
               (unsigned long)sdram_report.errors, (unsigned long)sdram_test_ms);
        if (sdram_report.errors != 0U) {
            printf("Premiere erreur en 0x%08lX : attendu 0x%08lX, lu 0x%08lX\n",
                   (unsigned long)sdram_report.first_address, (unsigned long)sdram_report.expected,
                   (unsigned long)sdram_report.read);
        }
    }
    static const char *const lcd_messages[] = {
        [LCD_OK]          = "pret",
        [LCD_ERROR_DSI]   = "liaison DSI en echec",
        [LCD_ERROR_ID]    = "puce absente ou inattendue",
        [LCD_ERROR_LTDC]  = "LTDC en echec",
        [LCD_ERROR_PANEL] = "reglage de la puce en echec",
    };
    printf("Ecran %s (identifiant 0x%02lX), image %s\n", lcd_messages[lcd_status],
           (unsigned long)lcd_id(), picture_names[display_model]);
    if (ui_ready) {
        printf("LVGL : %lu morceaux affiches, travail %lu ms au plus, memoire %lu %%\n",
               (unsigned long)ui_stats.flush_count, (unsigned long)ui_stats.process_max_ms,
               (unsigned long)ui_stats.mem_used_percent);
        printf("Tactile vu par LVGL : %lu appuis, %lu erreurs I2C\n",
               (unsigned long)ui_stats.touch_presses, (unsigned long)ui_stats.touch_errors);
    } else {
        printf("LVGL en echec\n");
    }
    printf("> %.*s", (int)line_len, line);
}

/* Durée en µs affichée en ms avec deux décimales, et débit en Ko/s pour les blocs de test */
static void print_duration(const char *what, uint32_t us)
{
    printf("%s en %lu,%02lu ms, %lu Ko/s", what, (unsigned long)(us / 1000U),
           (unsigned long)((us % 1000U) / 10U),
           (unsigned long)((STORAGE_TEST_BYTES / 1024U) * 1000000UL / us));
}

/* Nom du type de partition (table MBR du bloc 0) */
static const char *partition_name(uint8_t type)
{
    switch (type) {
    case 0x00U: return "vide";
    case 0x01U: return "FAT12";
    case 0x04U: case 0x06U: case 0x0EU: return "FAT16";
    case 0x07U: return "exFAT ou NTFS";
    case 0x0BU: case 0x0CU: return "FAT32";
    case 0x83U: return "Linux";
    default: return "autre";
    }
}

/* Compte rendu de la tâche stockage */
static void console_report_storage(void)
{
    static const char *const steps[] = {
        [TEST_SAVE]    = "sauvegarde",
        [TEST_WRITE]   = "ecriture",
        [TEST_READ]    = "relecture",
        [TEST_RESTORE] = "remise du contenu d'origine",
        [TEST_VERIFY]  = "verification de la remise",
    };
    const storage_report_t *r = &storage_report;
    const sd_info_t *info = &r->info;

    printf("\r\033[K");
    if (r->present != 1) {
        printf((r->present == 0) ? "Pas de carte SD\n" : "Detection de la carte SD illisible (MFX)\n");
    } else if (!r->opened) {
        printf("La carte SD ne repond pas (erreur HAL 0x%08lX)\n", (unsigned long)r->hal_error);
    } else if (r->request == NOTIFY_SD_INFO) {
        printf("Carte %s : %lu Mo (%lu blocs de %u octets)\n",
               info->high_capacity ? "SDHC/SDXC" : "SDSC",
               (unsigned long)(info->block_count / (1024U * 1024U / SD_BLOCK_SIZE)),
               (unsigned long)info->block_count, SD_BLOCK_SIZE);
        printf("Fabricant 0x%02lX, OEM %s, produit %s version %lu.%lu, serie 0x%08lX, fabriquee %02lu/%lu\n",
               (unsigned long)info->manufacturer, info->oem, info->product,
               (unsigned long)(info->revision >> 4), (unsigned long)(info->revision & 0x0FU),
               (unsigned long)info->serial, (unsigned long)info->month, (unsigned long)info->year);
        printf("Bus 4 bits a %lu kHz, initialisation en %lu ms\n",
               (unsigned long)info->clock_khz, (unsigned long)info->init_ms);
        if (!r->block0_read) {
            printf("Lecture du bloc 0 impossible (erreur HAL 0x%08lX)\n", (unsigned long)r->hal_error);
        } else if (!r->signature_ok) {
            printf("Bloc 0 lu en %lu us : pas de signature 55 AA, carte non formatee\n",
                   (unsigned long)r->block0_us);
        } else {
            printf("Bloc 0 lu en %lu us : signature 55 AA, 1re partition 0x%02X (%s) a partir du bloc %lu\n",
                   (unsigned long)r->block0_us, r->partition_type,
                   partition_name(r->partition_type), (unsigned long)r->partition_first);
        }
    } else {
        printf("Test %lu : blocs %lu a %lu (%u Ko)\n", (unsigned long)r->number,
               (unsigned long)r->first_block,
               (unsigned long)(r->first_block + STORAGE_TEST_BLOCKS - 1U),
               STORAGE_TEST_BYTES / 1024U);
        if (r->write_us != 0U) {
            print_duration("Ecriture", r->write_us);
            printf("\n");
        }
        if (r->read_us != 0U) {
            print_duration("Relecture", r->read_us);
            printf(" : %lu octets differents\n", (unsigned long)r->diff_bytes);
        }
        if (r->restore_us != 0U && r->failed != TEST_VERIFY) {
            print_duration("Contenu d'origine remis", r->restore_us);
            printf(" : %lu octets differents\n", (unsigned long)r->restore_diff);
        }
        if (r->failed != TEST_DONE) {
            printf("Test SD en echec a l'etape %s (erreur HAL 0x%08lX)\n", steps[r->failed],
                   (unsigned long)r->hal_error);
        } else {
            printf("Test SD %s\n", (r->diff_bytes == 0U && r->restore_diff == 0U) ? "OK" : "EN ECHEC");
        }
    }
    printf("> %.*s", (int)line_len, line);
}

/* ===== 9. Tâche contrôleur ================================================== */
/* Ne se réveille que sur événement (WAKEUP, UART, joystick, potentiomètre, son, écran, signe de
 * vie) ou sur l'échéance de CONTROLLER_DEADLINE_MS, qui n'existe que pour recharger le chien de garde à temps. */

#define CONTROLLER_DEADLINE_MS 500U  /* < 2 s du chien de garde */
#define HEARTBEAT_TIMEOUT_MS   1000U /* clignoteur en marche muet plus longtemps : bloqué */
#define BUTTON_DEBOUNCE_MS     50U
#define CONTROLLER_PRIORITY    (tskIDLE_PRIORITY + 2U)
#define CONTROLLER_STACK_WORDS 1024U /* printf et écriture flash de boot_set_confirmed */

/* IWDG1 sur LSI : reset si non rechargé pendant 2 s. */
#define WATCHDOG_PRESCALER_DIV64 4U   /* 32 kHz / 64 = 500 Hz */
#define WATCHDOG_RELOAD          999U /* 1000 coups à 500 Hz = 2 s */

static void watchdog_start(void)
{
    IWDG1->KR = 0xCCCCU;
    IWDG1->KR = 0x5555U;
    IWDG1->PR = WATCHDOG_PRESCALER_DIV64;
    IWDG1->RLR = WATCHDOG_RELOAD;
    while (IWDG1->SR != 0U) {
    }
    IWDG1->KR = 0xAAAAU;
}

static void watchdog_feed(void)
{
    IWDG1->KR = 0xAAAAU;
}

/* Bouton WAKEUP (PA0, niveau haut quand appuyé) : interruption EXTI0 sur front montant. */
static void wakeup_irq_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE(); /* sélection du port de la ligne EXTI0 */
    gpio.Pin  = GPIO_PIN_0;
    gpio.Mode = GPIO_MODE_IT_RISING;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_0);
    HAL_NVIC_SetPriority(EXTI0_IRQn, IRQ_PRIORITY_KERNEL, 0U);
    HAL_NVIC_EnableIRQ(EXTI0_IRQn);
}

/* Interruption : seulement prévenir le contrôleur, le traitement se fait dans la tâche. */
void EXTI0_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;

    __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_0);
    xTaskNotifyFromISR(controller_handle, NOTIFY_WAKEUP, eSetBits, &woken);
    portYIELD_FROM_ISR(woken);
}

/* Bouton encore appuyé après l'anti-rebond : demande de mise à jour USB et reset. */
static void handle_wakeup(void)
{
    vTaskDelay(pdMS_TO_TICKS(BUTTON_DEBOUNCE_MS));
    if (!board_button_pressed()) {
        return;
    }
    board_led_on(BOARD_LED_RED);
    board_led_on(BOARD_LED_GREEN);
    printf("Mise a jour demandee : redemarrage\n");
    update_request_set();
    vTaskDelay(pdMS_TO_TICKS(200));
    NVIC_SystemReset();
}

/* Écran tactile : la tâche écran range l'action touchée et prévient le contrôleur, seul à
 * modifier le modèle.
 *   doigt -> LVGL (tâche écran) -> ui_action() -> NOTIFY_UI_ACTION -> ui_apply_actions() */
static volatile uint32_t ui_actions; /* un bit par ui_action_t */

void ui_action(ui_action_t action)
{
    taskENTER_CRITICAL();
    ui_actions |= 1UL << action;
    taskEXIT_CRITICAL();
    xTaskNotify(controller_handle, NOTIFY_UI_ACTION, eSetBits);
}

/* Contrôleur, sur NOTIFY_UI_ACTION */
static void ui_apply_actions(void)
{
    taskENTER_CRITICAL();
    uint32_t actions = ui_actions;
    ui_actions = 0U;
    taskEXIT_CRITICAL();

    if ((actions & (1UL << UI_ACTION_LED_NEXT)) != 0U) {
        model_set_color((model.color + 1U) % LED_COUNT);
    }
    if ((actions & (1UL << UI_ACTION_LED_RUN)) != 0U) {
        model_set_running(!model.running);
    }
    if ((actions & (1UL << UI_ACTION_SOUND)) != 0U) {
        sound_model.volume = pot_to_volume(pot_value);
        sound_model.on = !sound_model.on;
        sound_notify(SOUND_CHANGED); /* l'écran est mis à jour par NOTIFY_SOUND */
    }
    if (actions != 0U) {
        printf("\r\033[KEcran tactile : "); /* début de ligne, effacée (VT100) */
        if ((actions & (1UL << UI_ACTION_SOUND)) != 0U) {
            printf("son %s ; ", sound_model.on ? "demande" : "arrete");
        }
        model_print();
        printf("> %.*s", (int)line_len, line);
    }
}

#define STARTUP_TIMEOUT_MS     1500U /* < 2 s du chien de garde, rechargé juste avant */

/* Démarrage : attend que le clignoteur ET le potentiomètre soient prêts (groupe
 * d'événements) ; confirme l'image auprès de MCUboot seulement dans ce cas. Sinon, l'image
 * n'est pas confirmée et MCUboot reviendra à la version précédente au prochain reset. */
static void wait_ready_and_confirm(void)
{
    watchdog_feed();
    EventBits_t ready = xEventGroupWaitBits(system_events, EVT_ALL_READY,
                                            pdFALSE,  /* bits laissés posés : ce sont des états */
                                            pdTRUE,   /* tous les bits (ET), pas un seul (OU) */
                                            pdMS_TO_TICKS(STARTUP_TIMEOUT_MS));
    if ((ready & EVT_ALL_READY) != EVT_ALL_READY) {
        printf("Demarrage incomplet (clignoteur %s, potentiometre %s) : image non confirmee\n",
               (ready & EVT_BLINKER_READY) ? "pret" : "absent",
               (ready & EVT_POT_READY) ? "pret" : "absent");
        return;
    }
#ifndef APP_NO_CONFIRM
    if (boot_set_confirmed() != 0) {
        board_error();
    }
    printf("Image confirmee (clignoteur et potentiometre prets)\n");
#endif
}

/* Lance le clignoteur et le potentiomètre, confirme l'image quand tout est prêt, puis traite
 * les événements. Recharge le chien de garde tant que le clignoteur en marche donne signe de
 * vie (ou qu'il est arrêté volontairement). */
static void controller_task(void *arg)
{
    (void)arg;
    int reported = 0;

    if (xTaskCreate(blinker_task, "clignoteur", BLINKER_STACK_WORDS, NULL,
                    BLINKER_PRIORITY, &blinker_handle) != pdPASS) {
        board_error();
    }
    wakeup_irq_init();
    console_rx_start();
    pot_start();
    joy_start();
    touch_start(); /* après joy_start() : le bus I2C1 est configuré par joystick_init() */
    storage_start(); /* après joy_start() : détection de la carte SD par le MFX */
    sound_start();
    display_start();

    wait_ready_and_confirm();
    watchdog_feed(); /* l'attente a pu durer 1,5 s, la première échéance ajoute 0,5 s */
    heartbeat_tick = xTaskGetTickCount();
    sound_apply_pot();  /* première position : volume, et son en marche hors butée basse */
    pot_model_update();
    printf("Taper help pour la liste des commandes\n> ");

    for (;;) {
        /* Dort jusqu'à un événement ou à l'échéance ; "events" reçoit les bits posés,
         * remis à zéro à la sortie. */
        uint32_t events = 0;
        xTaskNotifyWait(0U, UINT32_MAX, &events, pdMS_TO_TICKS(CONTROLLER_DEADLINE_MS));
        TickType_t now = xTaskGetTickCount();

        if ((events & NOTIFY_HEARTBEAT) != 0U) {
            heartbeat_tick = now;
        }
        if ((events & NOTIFY_UART) != 0U) {
            console_process();
        }
        if ((events & NOTIFY_POT) != 0U) {
            sound_apply_pot();
            pot_model_update();
        }
        if ((events & NOTIFY_SOUND) != 0U) {
            console_report_sound();
            ui_changed();
        }
        if ((events & NOTIFY_DISPLAY) != 0U) {
            console_report_display();
        }
        if ((events & NOTIFY_TOUCH) != 0U) {
            touch_poll();
        }
        if ((events & NOTIFY_UI_ACTION) != 0U) {
            ui_apply_actions();
        }
        if ((events & NOTIFY_STORAGE) != 0U) {
            console_report_storage();
        }
        if ((events & NOTIFY_WAKEUP) != 0U) {
            handle_wakeup();
        }

        /* PI8 aussi testée : un acquittement manqué (erreur I2C) la laisse à 1 sans nouveau front */
        if ((events & NOTIFY_JOY) != 0U ||
            (joystick_address() != 0U && joystick_irq_active())) {
            if (joy_handle_irq()) {
                events &= ~NOTIFY_JOY_STABLE; /* nouvel appui : attendre la nouvelle échéance */
            }
        }
        if ((events & NOTIFY_JOY_STABLE) != 0U) {
            uint32_t presses = joy_confirmed_presses();
            if (presses != 0U) {
                joy_press_count++;
                joy_apply(presses);
                joy_repeat_start(presses);
                console_report_joy(presses, "");
                events &= ~NOTIFY_JOY_REPEAT; /* échéance d'un appui précédent */
            }
        }
        if ((events & NOTIFY_JOY_REPEAT) != 0U) {
            uint32_t held = joy_repeat_check();
            if (held != 0U) {
                joy_apply(held);
                joy_repeat_arm(JOY_REPEAT_MS);
                console_report_joy(held, " (maintenu)");
            }
        }

        /* heure relue : "start" ou le joystick ont pu avancer heartbeat_tick */
        if (!model.running ||
            (xTaskGetTickCount() - heartbeat_tick) < pdMS_TO_TICKS(HEARTBEAT_TIMEOUT_MS)) {
            watchdog_feed();
            reported = 0;
        } else if (!reported) {
            printf("Clignoteur bloque : reset par le chien de garde\n");
            reported = 1;
        }
    }
}

/* ===== 10. Crochets du noyau et main() ======================================= */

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
    if (xTaskCreate(controller_task, "controleur", CONTROLLER_STACK_WORDS, NULL,
                    CONTROLLER_PRIORITY, &controller_handle) != pdPASS) {
        board_error();
    }

    vTaskStartScheduler();

    /* Atteint seulement si le tas est trop petit pour la tâche Idle */
    board_error();
}
