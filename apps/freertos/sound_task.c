/* Son : sous-tâche son (mélodie de melody.c jouée par SAI1 et DMA, codec WM8994),
 * volume réglé au potentiomètre. */
#include "app.h"

/* ===== Sous-tâche son (vue) ============================================== */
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

#define SOUND_HALF_FRAMES    480U  /* 10 ms par moitié, 100 réveils par seconde */
#define SOUND_HALF_SAMPLES   (2U * SOUND_HALF_FRAMES)
#define SOUND_AMPLITUDE_MAX  16384U /* -6 dB */
#define SOUND_FADE_STEP      4     /* volume modifié progressivement, sans claquement */
#define SOUND_SILENT_HALVES  3U    /* moitiés muettes jouées avant l'arrêt du DMA */

EventGroupHandle_t sound_events;
static int16_t sound_buffer[2U * SOUND_HALF_SAMPLES] AUDIO_DMA_BUFFER;

/* État affiché par le contrôleur, écrit par la tâche son. */
volatile uint32_t sound_codec_ready;
volatile uint32_t sound_playing;
volatile uint32_t sound_failed;       /* dernier démarrage en échec */
volatile uint32_t sound_refill_count; /* moitiés remplies */
volatile uint32_t sound_late_count;   /* retards */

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
void sound_notify(EventBits_t event)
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
uint32_t pot_to_volume(uint32_t value)
{
    uint32_t v = (value * SOUND_VOLUME_MAX) / POT_MAX;

    return (v * v) / SOUND_VOLUME_MAX;
}

/* Contrôleur, sur NOTIFY_POT : volume, et arrêt en butée basse. */
void sound_apply_pot(void)
{
    uint32_t value = pot_value;

    sound_model.volume = pot_to_volume(value);
    sound_model.on = (value >= POT_OFF);
    sound_notify(SOUND_CHANGED);
}

/* Contrôleur : lance la tâche son (bus I2C1 déjà configuré par joy_start). */
void sound_start(void)
{
    if (xTaskCreate(sound_task, "son", SOUND_STACK_WORDS, NULL, SOUND_PRIORITY, NULL) != pdPASS) {
        board_error();
    }
}
