/* Déclarations partagées par les fichiers de l'application FreeRTOS (voir main.c) :
 * modèle, bits de notification, et fonctions ou états qu'un fichier fournit à un autre. */
#ifndef APP_H
#define APP_H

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

/* ===== Modèle et notifications =========================================== */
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
 * La tâche son, elle, attend un groupe d'événements (sound_task.c). */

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

/* Groupe d'événements "système prêt" : des bits d'état qui restent posés, positionnés par
 * plusieurs sources et attendus ensemble par le contrôleur avant de confirmer l'image.
 *   EVT_BLINKER_READY  clignoteur (première inversion de la LED)
 *   EVT_POT_READY      interruption ADC (première conversion) */
#define EVT_BLINKER_READY    (1UL << 0)
#define EVT_POT_READY        (1UL << 1)
#define EVT_ALL_READY        (EVT_BLINKER_READY | EVT_POT_READY)

#define SOUND_VOLUME_MAX     1000U

typedef struct {
    volatile uint32_t on;             /* 1 : la mélodie est jouée */
    volatile uint32_t volume;         /* 0 à SOUND_VOLUME_MAX */
} sound_model_t;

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

/* Potentiomètre (inputs.c) */
#define POT_MAX              4095U /* 12 bits */
#define POT_OFF              64U   /* en dessous : butée basse, son arrêté */

/* Joystick (inputs.c) */
#define JOY_REPEAT_MS        150U /* entre deux répétitions */

/* Événements de la tâche son (sound_task.c) */
#define SOUND_CHANGED        (1UL << 0)
#define SOUND_HALF_PLAYED    (1UL << 1)
#define SOUND_FULL_PLAYED    (1UL << 2)
#define SOUND_PROBE          (1UL << 3)
#define SOUND_ALL            (SOUND_CHANGED | SOUND_HALF_PLAYED | SOUND_FULL_PLAYED | SOUND_PROBE)

/* Test de la carte SD (storage_task.c) */
#define STORAGE_TEST_BLOCKS  64U
#define STORAGE_TEST_BYTES   (STORAGE_TEST_BLOCKS * SD_BLOCK_SIZE)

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

/* ----- main.c ----- */
uint32_t apb1_timer_clock_hz(void);

/* ----- model.c ----- */
extern led_model_t model;
extern sound_model_t sound_model;
extern volatile picture_t display_model;
extern volatile uint32_t pot_model;
extern TaskHandle_t controller_handle;
extern TaskHandle_t blinker_handle;
extern TaskHandle_t display_handle;
extern TaskHandle_t storage_handle;
extern EventGroupHandle_t system_events;
extern SemaphoreHandle_t i2c_mutex;
extern TickType_t heartbeat_tick;
void ui_changed(void);
void model_set_color(led_t color);
void model_set_running(uint32_t running);
void model_set_half_period(uint32_t half_period_ms);
void model_print(void);

/* ----- controller.c ----- */
void watchdog_start(void);
void controller_start(void);

/* ----- inputs.c ----- */
extern volatile uint32_t pot_value;
extern volatile uint32_t pot_count;
extern uint32_t joy_press_count;
void pot_start(void);
void pot_model_update(void);
void joy_start(void);
int joy_handle_irq(void);
uint32_t joy_confirmed_presses(void);
void joy_apply(uint32_t presses);
void joy_repeat_arm(uint32_t delay_ms);
void joy_repeat_start(uint32_t presses);
uint32_t joy_repeat_check(void);
void joy_print(uint32_t mask);
void cmd_joy(void);
void touch_start(void);
void touch_poll(void);
void cmd_touch(const char *arg);
void wakeup_irq_init(void);
void handle_wakeup(void);

/* ----- leds_task.c ----- */
void blinker_start(void);

/* ----- sound_task.c ----- */
extern EventGroupHandle_t sound_events;
extern volatile uint32_t sound_codec_ready;
extern volatile uint32_t sound_playing;
extern volatile uint32_t sound_failed;
extern volatile uint32_t sound_refill_count;
extern volatile uint32_t sound_late_count;
void sound_notify(EventBits_t event);
uint32_t pot_to_volume(uint32_t value);
void sound_apply_pot(void);
void sound_start(void);

/* ----- display_task.c ----- */
extern volatile uint32_t sdram_ready;
extern volatile uint32_t sdram_test_ms;
extern sdram_report_t sdram_report;
extern volatile lcd_status_t lcd_status;
extern volatile uint32_t ui_ready;
extern ui_stats_t ui_stats;
extern const char *const picture_names[PICTURE_COUNT];
void display_start(void);

/* ----- storage_task.c ----- */
extern storage_report_t storage_report;
void storage_start(void);
void cmd_sd(const char *arg);

/* ----- commands.c ----- */
void console_rx_start(void);
void console_process(void);
void console_reprint_line(void);
void console_report_touch(const char *what, const touch_point_t *point);
void console_report_joy(uint32_t presses, const char *suffix);
void console_report_sound(void);
void console_report_display(void);
void console_report_storage(void);

#endif
