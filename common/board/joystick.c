/* Joystick de la STM32H757I-EVAL via le MFX (voir joystick.h). */
#include "joystick.h"
#include "i2c_bus.h"

/* Adresses possibles du MFX (8 bits) ; son identifiant est le complément de l'adresse. */
static const uint8_t mfx_addresses[] = {0x84U, 0x86U};

/* Registres du MFX (GPIO 0 à 7) */
#define MFX_ID                 0x00U
#define MFX_FW_VERSION         0x01U /* 2 octets */
#define MFX_IRQ_GPI_PENDING    0x0CU
#define MFX_GPIO_STATE         0x10U
#define MFX_SYS_CTRL           0x40U
#define MFX_IRQ_OUT            0x41U
#define MFX_IRQ_SRC_EN         0x42U
#define MFX_IRQ_GPI_SRC        0x48U
#define MFX_IRQ_GPI_EVT        0x4CU
#define MFX_IRQ_GPI_TYPE       0x50U
#define MFX_IRQ_GPI_ACK        0x54U
#define MFX_GPIO_DIR           0x60U
#define MFX_GPIO_TYPE          0x64U
#define MFX_GPIO_PUPD          0x68U
#define MFX_GPO_SET            0x6CU
#define MFX_GPO_CLR            0x70U

#define MFX_SYS_CTRL_SWRST     0x80U
#define MFX_SYS_CTRL_GPIO_EN   0x01U
#define MFX_IRQ_OUT_PP_HIGH    0x03U /* sortie push-pull, active à l'état haut */
#define MFX_IRQ_SRC_GPIO       0x01U

static uint8_t mfx_address; /* 0 : MFX absent */
static uint32_t mfx_firmware;

static int mfx_read(uint8_t reg, uint8_t *data, uint16_t len)
{
    return i2c_bus_read8(mfx_address, reg, data, len);
}

static int mfx_write(uint8_t reg, uint8_t value)
{
    return i2c_bus_write8(mfx_address, reg, value);
}

/* Modifie seulement les bits du joystick dans un registre GPIO du MFX. */
static int mfx_set_joystick_bits(uint8_t reg, int set)
{
    uint8_t value;

    if (mfx_read(reg, &value, 1U) != 0) {
        return -1;
    }
    value = set ? (uint8_t)(value | JOYSTICK_ALL) : (uint8_t)(value & ~JOYSTICK_ALL);
    return mfx_write(reg, value);
}

/* Cherche le MFX aux deux adresses possibles et vérifie son identifiant. */
static int mfx_find(void)
{
    for (unsigned i = 0; i < sizeof(mfx_addresses); i++) {
        uint8_t id = 0;

        mfx_address = mfx_addresses[i];
        if (i2c_bus_probe(mfx_address) == 0 &&
            mfx_read(MFX_ID, &id, 1U) == 0 && id == (uint8_t)~mfx_address) {
            return 0;
        }
    }
    return -1;
}

/* GPIO 0 à 4 du MFX en entrée avec rappel à 1 (un appui met la broche à 0), événement sur
 * front descendant, sortie d'interruption active à 1. */
static int mfx_configure(void)
{
    uint8_t version[2];

    if (mfx_write(MFX_SYS_CTRL, MFX_SYS_CTRL_SWRST) != 0) {
        return -1;
    }
    HAL_Delay(10); /* redémarrage du MFX */

    if (mfx_read(MFX_FW_VERSION, version, 2U) != 0 ||
        mfx_write(MFX_IRQ_OUT, MFX_IRQ_OUT_PP_HIGH) != 0) {
        return -1;
    }
    HAL_Delay(1);
    if (mfx_write(MFX_SYS_CTRL, MFX_SYS_CTRL_GPIO_EN) != 0) {
        return -1;
    }
    HAL_Delay(1);

    if (mfx_set_joystick_bits(MFX_GPIO_DIR, 0) != 0 ||     /* entrée */
        mfx_set_joystick_bits(MFX_GPIO_TYPE, 1) != 0 ||    /* avec rappel */
        mfx_set_joystick_bits(MFX_GPIO_PUPD, 1) != 0 ||    /* rappel à 1 */
        mfx_set_joystick_bits(MFX_IRQ_GPI_EVT, 1) != 0 ||  /* sur front */
        mfx_set_joystick_bits(MFX_IRQ_GPI_TYPE, 0) != 0 || /* descendant */
        mfx_write(MFX_IRQ_GPI_ACK, JOYSTICK_ALL) != 0 ||
        mfx_set_joystick_bits(MFX_IRQ_GPI_SRC, 1) != 0 ||
        mfx_write(MFX_IRQ_SRC_EN, MFX_IRQ_SRC_GPIO) != 0) {
        return -1;
    }
    HAL_Delay(1);
    mfx_firmware = ((uint32_t)version[0] << 8) | version[1];
    return 0;
}

int joystick_init(void)
{
    mfx_firmware = 0;
    if (i2c_bus_init() != 0 || mfx_find() != 0 || mfx_configure() != 0) {
        mfx_address = 0;
        return -1;
    }
    return 0;
}

uint32_t joystick_address(void)
{
    return mfx_address;
}

uint32_t joystick_firmware(void)
{
    return mfx_firmware;
}

int joystick_take_events(uint32_t *events)
{
    uint8_t pending;

    *events = 0;
    /* Relecture après acquittement : un appui arrivé entre la lecture et l'acquittement
     * laisserait PI8 à 1 sans nouveau front. */
    for (int i = 0; i < 3; i++) {
        if (mfx_read(MFX_IRQ_GPI_PENDING, &pending, 1U) != 0) {
            return -1;
        }
        if (pending == 0U) {
            break;
        }
        *events |= pending & JOYSTICK_ALL;
        if (mfx_write(MFX_IRQ_GPI_ACK, pending) != 0) {
            return -1;
        }
    }
    return 0;
}

int joystick_read(uint32_t *pressed)
{
    uint8_t state;

    if (mfx_read(MFX_GPIO_STATE, &state, 1U) != 0) {
        return -1;
    }
    *pressed = (uint32_t)~state & JOYSTICK_ALL;
    return 0;
}

int joystick_irq_active(void)
{
    return HAL_GPIO_ReadPin(JOYSTICK_IRQ_PORT, JOYSTICK_IRQ_PIN) == GPIO_PIN_SET;
}

/* Registres GPIO du MFX : un octet par groupe de 8 broches (GPIO 0-7, puis 8-15). Modifie
 * seulement les bits du masque. */
static int mfx_update_bits(uint8_t reg, uint32_t mask, int set)
{
    for (unsigned i = 0; i < 2U; i++) {
        uint8_t bits = (uint8_t)(mask >> (8U * i));
        uint8_t value;

        if (bits == 0U) {
            continue;
        }
        if (mfx_read((uint8_t)(reg + i), &value, 1U) != 0) {
            return -1;
        }
        value = set ? (uint8_t)(value | bits) : (uint8_t)(value & ~bits);
        if (mfx_write((uint8_t)(reg + i), value) != 0) {
            return -1;
        }
    }
    return 0;
}

/* Écrit le masque dans GPO_SET ou GPO_CLR (un bit à 1 agit sur la broche). */
static int mfx_write_bits(uint8_t reg, uint32_t mask)
{
    for (unsigned i = 0; i < 2U; i++) {
        uint8_t bits = (uint8_t)(mask >> (8U * i));

        if (bits != 0U && mfx_write((uint8_t)(reg + i), bits) != 0) {
            return -1;
        }
    }
    return 0;
}

int mfx_gpio_input_pullup(uint32_t mask)
{
    if (mfx_address == 0U) {
        return -1;
    }
    if (mfx_update_bits(MFX_GPIO_DIR, mask, 0) != 0 ||   /* entrée */
        mfx_update_bits(MFX_GPIO_TYPE, mask, 1) != 0 ||  /* avec rappel */
        mfx_update_bits(MFX_GPIO_PUPD, mask, 1) != 0) {  /* rappel à 1 */
        return -1;
    }
    return 0;
}

int mfx_gpio_output(uint32_t mask, int high)
{
    if (mfx_address == 0U) {
        return -1;
    }
    /* Niveau d'abord, puis passage en sortie : la broche ne passe jamais par l'autre niveau */
    if (mfx_write_bits(high ? MFX_GPO_SET : MFX_GPO_CLR, mask) != 0 ||
        mfx_update_bits(MFX_GPIO_TYPE, mask, 0) != 0 ||  /* push-pull */
        mfx_update_bits(MFX_GPIO_DIR, mask, 1) != 0) {   /* sortie */
        return -1;
    }
    return 0;
}

int mfx_gpio_read(uint32_t *state)
{
    uint8_t value[2];

    if (mfx_address == 0U || mfx_read(MFX_GPIO_STATE, value, 2U) != 0) {
        return -1;
    }
    *state = ((uint32_t)value[1] << 8) | value[0];
    return 0;
}
