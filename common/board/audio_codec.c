/* Codec audio WM8994 (voir audio_codec.h). */
#include "audio_codec.h"
#include "i2c_bus.h"

#define REG_ID               0x0000U /* lecture : identifiant ; écriture : reset du codec */
#define REG_POWER_1          0x0001U
#define REG_POWER_5          0x0005U
#define REG_HP_LEFT_VOLUME   0x001CU
#define REG_HP_RIGHT_VOLUME  0x001DU
#define REG_OUTPUT_MIXER_L   0x002DU
#define REG_OUTPUT_MIXER_R   0x002EU
#define REG_ANTIPOP_2        0x0039U
#define REG_CHARGE_PUMP      0x004CU
#define REG_DC_SERVO         0x0054U
#define REG_DC_SERVO_STATUS  0x0058U
#define REG_ANALOG_HP        0x0060U
#define REG_REVISION         0x0100U
#define REG_AIF1_CLOCK       0x0200U
#define REG_CLOCKING_1       0x0208U
#define REG_AIF1_RATE        0x0210U
#define REG_AIF1_CONTROL     0x0300U
#define REG_AIF1_MASTER      0x0302U
#define REG_AIF1_DAC1_FILTER 0x0420U
#define REG_DAC1_LEFT_MIXER  0x0601U
#define REG_DAC1_RIGHT_MIXER 0x0602U
#define REG_DAC1_LEFT_VOL    0x0610U
#define REG_DAC1_RIGHT_VOL   0x0611U

/* Volume casque : pas de 1 dB, 0x39 = 0 dB ; 0x1B = -30 dB */
#define HP_VOLUME            0x1BU
#define HP_VOLUME_UPDATE     0x0100U
#define HP_ZERO_CROSS        0x0080U
#define HP_UNMUTE            0x0040U

static uint16_t codec_id;
static uint16_t codec_revision;
static uint16_t codec_dc_servo;

typedef struct {
    uint16_t reg;
    uint16_t value;
    uint16_t delay_ms; /* attente après l'écriture */
} codec_write_t;

/* Reset du codec, entrée I2S, trajet AIF1 -> DAC1 -> casque, sorties muettes */
static const codec_write_t start_sequence[] = {
    {REG_ID,               0x0000U, 10U},  /* reset */
    {REG_ANTIPOP_2,        0x006CU, 0U},   /* montée douce de VMID */
    {REG_POWER_1,          0x0003U, 50U},  /* polarisation et VMID */

    {REG_AIF1_RATE,        0x0083U, 0U},   /* 48 kHz, MCLK = 256 x fs */
    {REG_AIF1_CONTROL,     0x4010U, 0U},   /* I2S, 16 bits */
    {REG_AIF1_MASTER,      0x0000U, 0U},   /* codec esclave */
    {REG_AIF1_CLOCK,       0x0001U, 0U},   /* horloge AIF1 = MCLK1 */
    {REG_CLOCKING_1,       0x000AU, 0U},   /* horloges du traitement numérique */

    {REG_POWER_5,          0x0303U, 0U},   /* AIF1 DAC1 et DAC1, gauche et droite */
    {REG_DAC1_LEFT_MIXER,  0x0001U, 0U},   /* AIF1 gauche -> DAC1 gauche */
    {REG_DAC1_RIGHT_MIXER, 0x0001U, 0U},   /* AIF1 droite -> DAC1 droite */
    {REG_OUTPUT_MIXER_L,   0x0100U, 0U},   /* DAC1 gauche -> casque gauche */
    {REG_OUTPUT_MIXER_R,   0x0100U, 0U},   /* DAC1 droite -> casque droite */
    {REG_HP_LEFT_VOLUME,   HP_VOLUME, 0U}, /* muet */
    {REG_HP_RIGHT_VOLUME,  HP_VOLUME_UPDATE | HP_VOLUME, 0U},

    {REG_POWER_1,          0x0303U, 0U},   /* étages d'entrée du casque */
    {REG_ANALOG_HP,        0x0022U, 0U},   /* étages intermédiaires */
    {REG_CHARGE_PUMP,      0x9F25U, 15U},  /* alimentation négative du casque */
    {REG_DC_SERVO,         0x0033U, 260U}, /* réglage de la tension continue de sortie */
    {REG_ANALOG_HP,        0x00EEU, 0U},   /* étages de sortie */

    {REG_DAC1_LEFT_VOL,    0x00C0U, 0U},   /* 0 dB, audible */
    {REG_DAC1_RIGHT_VOL,   0x01C0U, 0U},
    {REG_AIF1_DAC1_FILTER, 0x0000U, 0U},   /* audible */
};

int audio_codec_detect(void)
{
    codec_id = 0;
    codec_revision = 0;
    if (i2c_bus_read16(AUDIO_CODEC_ADDRESS, REG_ID, &codec_id) != 0 ||
        i2c_bus_read16(AUDIO_CODEC_ADDRESS, REG_REVISION, &codec_revision) != 0) {
        return -1;
    }
    return (codec_id == AUDIO_CODEC_ID) ? 0 : -1;
}

uint16_t audio_codec_id(void)
{
    return codec_id;
}

uint16_t audio_codec_revision(void)
{
    return codec_revision;
}

int audio_codec_start(void)
{
    for (unsigned i = 0; i < sizeof(start_sequence) / sizeof(start_sequence[0]); i++) {
        const codec_write_t *w = &start_sequence[i];

        if (i2c_bus_write16(AUDIO_CODEC_ADDRESS, w->reg, w->value) != 0) {
            return -1;
        }
        if (w->delay_ms != 0U) {
            HAL_Delay(w->delay_ms);
        }
    }
    return i2c_bus_read16(AUDIO_CODEC_ADDRESS, REG_DC_SERVO_STATUS, &codec_dc_servo);
}

int audio_codec_mute(int mute)
{
    uint16_t value = HP_ZERO_CROSS | HP_VOLUME | (mute ? 0U : HP_UNMUTE);

    if (i2c_bus_write16(AUDIO_CODEC_ADDRESS, REG_HP_LEFT_VOLUME, value) != 0) {
        return -1;
    }
    return i2c_bus_write16(AUDIO_CODEC_ADDRESS, REG_HP_RIGHT_VOLUME, HP_VOLUME_UPDATE | value);
}

uint16_t audio_codec_dc_servo(void)
{
    return codec_dc_servo;
}
