/* Tâche contrôleur : seule à modifier le modèle. Traite les événements, recharge le chien de
 * garde et confirme l'image auprès de MCUboot. */
#include "app.h"

/* ===== Tâche contrôleur ================================================== */
/* Ne se réveille que sur événement (WAKEUP, UART, joystick, potentiomètre, son, écran, signe de
 * vie) ou sur l'échéance de CONTROLLER_DEADLINE_MS, qui n'existe que pour recharger le chien de garde à temps. */

#define CONTROLLER_DEADLINE_MS 500U  /* < 2 s du chien de garde */
#define HEARTBEAT_TIMEOUT_MS   1000U /* clignoteur en marche muet plus longtemps : bloqué */
#define CONTROLLER_PRIORITY    (tskIDLE_PRIORITY + 2U)
#define CONTROLLER_STACK_WORDS 1024U /* printf et écriture flash de boot_set_confirmed */

/* IWDG1 sur LSI : reset si non rechargé pendant 2 s. */
#define WATCHDOG_PRESCALER_DIV64 4U   /* 32 kHz / 64 = 500 Hz */
#define WATCHDOG_RELOAD          999U /* 1000 coups à 500 Hz = 2 s */

void watchdog_start(void)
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
        console_reprint_line();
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

    blinker_start();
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

/* main() : crée la tâche contrôleur, qui lance les autres. */
void controller_start(void)
{
    if (xTaskCreate(controller_task, "controleur", CONTROLLER_STACK_WORDS, NULL,
                    CONTROLLER_PRIORITY, &controller_handle) != pdPASS) {
        board_error();
    }
}
