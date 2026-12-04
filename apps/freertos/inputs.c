/* Entrées : potentiomètre (ADC1 + TIM3), joystick (MFX), bouton WAKEUP, dalle tactile.
 * Les interruptions préviennent le contrôleur, qui fait le traitement. */
#include "app.h"

/* ===== Potentiomètre ===================================================== */
/* RV1 sur PA0_C (entrée analogique ADC12_INP0 : ADC1, canal 0). PA0_C et PA0 (WAKEUP) sont
 * deux pattes séparées tant que l'interrupteur SYSCFG_PMCR.PA0SO reste ouvert (état du reset).
 *   1. TIM3 déborde toutes les POT_PERIOD_MS et envoie TRGO à l'ADC (matériel seul) ;
 *   2. l'ADC1 convertit puis lève EOC -> interruption ADC_IRQHandler ;
 *   3. l'interruption lit ADC1->DR (ce qui efface EOC) et range la valeur (commande "pot") ;
 *   4. si la valeur s'écarte d'au moins POT_HYSTERESIS de la dernière valeur notifiée,
 *      l'interruption pose NOTIFY_POT chez le contrôleur (le bruit de mesure est ignoré).
 * La première conversion sert de référence : rien n'est notifié au démarrage. */

#define POT_PERIOD_MS        50U   /* 20 conversions par seconde */
#define POT_HYSTERESIS       32U   /* environ 1 % de la course */

static ADC_HandleTypeDef pot_adc;
volatile uint32_t pot_value; /* dernière conversion (0 à POT_MAX) */
volatile uint32_t pot_count; /* nombre de conversions depuis le démarrage */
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
void pot_start(void)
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

/* Contrôleur : position du potentiomètre, pour l'écran. */
void pot_model_update(void)
{
    pot_model = (pot_value * 100U + POT_MAX / 2U) / POT_MAX;
    ui_changed();
}

/* ===== Joystick ========================================================== */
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
uint32_t joy_press_count;          /* appuis confirmés */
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
void joy_start(void)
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
int joy_handle_irq(void)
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
uint32_t joy_confirmed_presses(void)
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
void joy_apply(uint32_t presses)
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
void joy_repeat_arm(uint32_t delay_ms)
{
    if (joy_can_repeat(joy_held)) {
        xTimerChangePeriod(joy_repeat_timer, pdMS_TO_TICKS(delay_ms), 0U); /* relance aussi */
    } else {
        joy_held = 0U;
    }
}

/* Après un appui confirmé : une direction seule prépare la répétition. */
void joy_repeat_start(uint32_t presses)
{
    uint32_t direction = presses & JOY_REPEATABLE;

    if (direction != 0U && (direction & (direction - 1U)) == 0U) { /* un seul bit */
        joy_held = direction;
        joy_repeat_arm(JOY_REPEAT_DELAY_MS);
    }
}

/* NOTIFY_JOY_REPEAT : direction à répéter si elle est encore appuyée, 0 sinon. */
uint32_t joy_repeat_check(void)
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

void joy_print(uint32_t mask)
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
void cmd_joy(void)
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

/* ===== Dalle tactile ===================================================== */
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

static void touch_timer_callback(TimerHandle_t timer)
{
    (void)timer;
    xTaskNotify(controller_handle, NOTIFY_TOUCH, eSetBits);
}

/* Cherche la dalle et prépare la minuterie de suivi (arrêtée). */
void touch_start(void)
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
void touch_poll(void)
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
void cmd_touch(const char *arg)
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

/* ===== Bouton WAKEUP ===================================================== */

#define BUTTON_DEBOUNCE_MS     50U

/* Bouton WAKEUP (PA0, niveau haut quand appuyé) : interruption EXTI0 sur front montant. */
void wakeup_irq_init(void)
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
void handle_wakeup(void)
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
