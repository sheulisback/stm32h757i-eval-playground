/* Mélodie à deux voix (voir melody.h).
 *   1. chaque voix lit sa partition : une note (numéro MIDI) et une durée en croches ;
 *   2. une phase avance à la fréquence de la note dans une table de sinus ;
 *   3. une enveloppe donne à chaque note son attaque, sa décroissance et sa fin. */
#include "melody.h"

#define SINE_SIZE        256U
#define NOTE_COUNT       128U
#define LEVEL_MAX        32767
#define EIGHTHS_PER_SEC  4U   /* croche de 250 ms : noire à 120 par minute */

typedef struct {
    uint8_t note;    /* 69 = la 440 Hz, un demi-ton par unité */
    uint8_t eighths; /* durée en croches */
} score_t;

typedef struct {
    const score_t *score;
    uint32_t count;
    int32_t sustain;   /* niveau atteint à la fin de la note */
    uint32_t index;
    uint32_t phase;
    uint32_t step;
    uint32_t length;   /* durée de la note, en échantillons */
    uint32_t position; /* échantillons déjà joués */
} voice_t;

/* Ré mineur, huit mesures de huit croches */
static const score_t lead_score[] = {
    {62, 3}, {65, 1}, {69, 2}, {67, 2},
    {65, 1}, {64, 1}, {62, 2}, {69, 4},
    {70, 3}, {69, 1}, {67, 2}, {65, 2},
    {67, 1}, {69, 1}, {64, 2}, {69, 4},
    {74, 3}, {72, 1}, {70, 2}, {69, 2},
    {70, 1}, {72, 1}, {74, 2}, {77, 4},
    {76, 2}, {74, 1}, {72, 1}, {70, 2}, {67, 2},
    {69, 2}, {73, 2}, {74, 4},
};

/* Basse : une note par croche */
static const score_t bass_score[] = {
    {50, 1}, {50, 1}, {57, 1}, {50, 1}, {50, 1}, {50, 1}, {57, 1}, {50, 1},
    {50, 1}, {50, 1}, {57, 1}, {50, 1}, {45, 1}, {45, 1}, {52, 1}, {45, 1},
    {46, 1}, {46, 1}, {53, 1}, {46, 1}, {43, 1}, {43, 1}, {50, 1}, {43, 1},
    {45, 1}, {45, 1}, {52, 1}, {45, 1}, {45, 1}, {45, 1}, {52, 1}, {45, 1},
    {46, 1}, {46, 1}, {53, 1}, {46, 1}, {46, 1}, {46, 1}, {53, 1}, {46, 1},
    {43, 1}, {43, 1}, {50, 1}, {43, 1}, {41, 1}, {41, 1}, {48, 1}, {41, 1},
    {48, 1}, {48, 1}, {55, 1}, {48, 1}, {43, 1}, {43, 1}, {50, 1}, {43, 1},
    {45, 1}, {45, 1}, {52, 1}, {45, 1}, {50, 1}, {50, 1}, {57, 1}, {50, 1},
};

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static int16_t sine[SINE_SIZE];
static uint32_t note_step[NOTE_COUNT]; /* avance de phase par échantillon */
static uint32_t samples_per_eighth;
static uint32_t attack_samples;        /* 5 ms */
static uint32_t release_samples;       /* 20 ms */

static voice_t lead = {.score = lead_score, .count = COUNT(lead_score), .sustain = LEVEL_MAX / 2};
static voice_t bass = {.score = bass_score, .count = COUNT(bass_score), .sustain = LEVEL_MAX / 8};

void melody_init(uint32_t rate_hz)
{
    /* Sinus par récurrence : s(n+1) = 2 cos(a) s(n) - s(n-1), a = 2 pi / 256 */
    double previous = -0.024541228522912288; /* sin(-a) */
    double current = 0.0;

    for (uint32_t i = 0; i < SINE_SIZE; i++) {
        sine[i] = (int16_t)(current * 32767.0);
        double next = 1.9993976373924085 * current - previous;
        previous = current;
        current = next;
    }

    /* Un demi-ton : fréquence multipliée par 2 puissance 1/12 */
    double frequency = 8.175798915643707; /* note 0 */
    for (uint32_t i = 0; i < NOTE_COUNT; i++) {
        note_step[i] = (uint32_t)(frequency * 4294967296.0 / (double)rate_hz);
        frequency *= 1.0594630943592953;
    }

    samples_per_eighth = rate_hz / EIGHTHS_PER_SEC;
    attack_samples = rate_hz / 200U;
    release_samples = rate_hz / 50U;
    melody_restart();
}

static void load_note(voice_t *voice)
{
    const score_t *note = &voice->score[voice->index];

    voice->step = note_step[note->note];
    voice->length = note->eighths * samples_per_eighth;
    voice->position = 0U;
}

static void restart_voice(voice_t *voice)
{
    voice->index = 0U;
    voice->phase = 0U;
    load_note(voice);
}

void melody_restart(void)
{
    restart_voice(&lead);
    restart_voice(&bass);
}

/* Enveloppe : montée, puis descente régulière vers "sustain", puis extinction. */
static int32_t envelope(const voice_t *voice)
{
    uint32_t remaining = voice->length - voice->position;
    int32_t level = LEVEL_MAX - (int32_t)(((int64_t)(LEVEL_MAX - voice->sustain) * voice->position) /
                                          voice->length);

    if (voice->position < attack_samples) {
        level = (int32_t)(((int64_t)level * voice->position) / attack_samples);
    }
    if (remaining < release_samples) {
        level = (int32_t)(((int64_t)level * remaining) / release_samples);
    }
    return level;
}

/* Fondamentale et deux harmoniques (7/8 de la pleine échelle au plus), puis enveloppe. */
static int32_t voice_next(voice_t *voice)
{
    int32_t s1 = sine[voice->phase >> 24];
    int32_t s2 = sine[(voice->phase * 2U) >> 24];
    int32_t s3 = sine[(voice->phase * 3U) >> 24];
    int32_t value = (4 * s1 + 2 * s2 + s3) / 8;

    value = (value * envelope(voice)) >> 15;
    voice->phase += voice->step;
    if (++voice->position >= voice->length) {
        voice->index = (voice->index + 1U) % voice->count;
        load_note(voice);
    }
    return value;
}

int32_t melody_next(void)
{
    return (5 * voice_next(&lead) + 3 * voice_next(&bass)) / 8;
}
