/* Bus I2C1 partagé (voir i2c_bus.h). */
#include "i2c_bus.h"

/* PB6 (SCL), PB7 (SDA) */
#define I2C_PORT        GPIOB
#define I2C_SCL_PIN     GPIO_PIN_6
#define I2C_SDA_PIN     GPIO_PIN_7
#define I2C_TIMEOUT_MS  10U

/* 100 kHz pour une horloge de 100 MHz (PCLK1) : pas de 100 ns (PRESC = 9),
 * SCLDEL 1,3 µs, SDADEL 0,3 µs, SCL haut 4,4 µs, SCL bas 5,1 µs. */
#define I2C_TIMING      0x90C32B32U

static I2C_HandleTypeDef i2c;

__weak int i2c_bus_lock(void)
{
    return 0;
}

__weak void i2c_bus_unlock(void)
{
}

/* Un reset pendant une lecture peut laisser un circuit bloquer SDA à 0 : jusqu'à 9 coups
 * d'horloge à la main le font terminer son octet. */
static void i2c_release_bus(void)
{
    GPIO_InitTypeDef gpio = {0};

    HAL_GPIO_WritePin(I2C_PORT, I2C_SCL_PIN | I2C_SDA_PIN, GPIO_PIN_SET);
    gpio.Pin   = I2C_SCL_PIN | I2C_SDA_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(I2C_PORT, &gpio);
    HAL_Delay(1);

    for (int i = 0; i < 9 && HAL_GPIO_ReadPin(I2C_PORT, I2C_SDA_PIN) == GPIO_PIN_RESET; i++) {
        HAL_GPIO_WritePin(I2C_PORT, I2C_SCL_PIN, GPIO_PIN_RESET);
        HAL_Delay(1);
        HAL_GPIO_WritePin(I2C_PORT, I2C_SCL_PIN, GPIO_PIN_SET);
        HAL_Delay(1);
    }
}

int i2c_bus_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    HAL_StatusTypeDef status;

    if (i2c_bus_lock() != 0) {
        return -1;
    }
    __HAL_RCC_GPIOB_CLK_ENABLE();
    i2c_release_bus();

    gpio.Pin       = I2C_SCL_PIN | I2C_SDA_PIN;
    gpio.Mode      = GPIO_MODE_AF_OD;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF4_I2C1;
    HAL_GPIO_Init(I2C_PORT, &gpio);

    __HAL_RCC_I2C123_CONFIG(RCC_I2C123CLKSOURCE_D2PCLK1);
    __HAL_RCC_I2C1_CLK_ENABLE();
    __HAL_RCC_I2C1_FORCE_RESET();
    __HAL_RCC_I2C1_RELEASE_RESET();

    i2c.Instance              = I2C1;
    i2c.Init.Timing           = I2C_TIMING;
    i2c.Init.OwnAddress1      = 0;
    i2c.Init.AddressingMode   = I2C_ADDRESSINGMODE_7BIT;
    i2c.Init.DualAddressMode  = I2C_DUALADDRESS_DISABLE;
    i2c.Init.OwnAddress2      = 0;
    i2c.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
    i2c.Init.GeneralCallMode  = I2C_GENERALCALL_DISABLE;
    i2c.Init.NoStretchMode    = I2C_NOSTRETCH_DISABLE;
    status = HAL_I2C_Init(&i2c);
    i2c_bus_unlock();
    return (status == HAL_OK) ? 0 : -1;
}

int i2c_bus_probe(uint8_t address)
{
    if (i2c_bus_lock() != 0) {
        return -1;
    }
    HAL_StatusTypeDef status = HAL_I2C_IsDeviceReady(&i2c, address, 2U, I2C_TIMEOUT_MS);
    i2c_bus_unlock();
    return (status == HAL_OK) ? 0 : -1;
}

/* Lecture et écriture sous verrou ; reg_size : I2C_MEMADD_SIZE_8BIT ou I2C_MEMADD_SIZE_16BIT */
static int i2c_read(uint8_t address, uint16_t reg, uint16_t reg_size, uint8_t *data, uint16_t len)
{
    if (i2c_bus_lock() != 0) {
        return -1;
    }
    HAL_StatusTypeDef status = HAL_I2C_Mem_Read(&i2c, address, reg, reg_size, data, len,
                                                I2C_TIMEOUT_MS);
    i2c_bus_unlock();
    return (status == HAL_OK) ? 0 : -1;
}

static int i2c_write(uint8_t address, uint16_t reg, uint16_t reg_size, uint8_t *data, uint16_t len)
{
    if (i2c_bus_lock() != 0) {
        return -1;
    }
    HAL_StatusTypeDef status = HAL_I2C_Mem_Write(&i2c, address, reg, reg_size, data, len,
                                                 I2C_TIMEOUT_MS);
    i2c_bus_unlock();
    return (status == HAL_OK) ? 0 : -1;
}

int i2c_bus_read8(uint8_t address, uint8_t reg, uint8_t *data, uint16_t len)
{
    return i2c_read(address, reg, I2C_MEMADD_SIZE_8BIT, data, len);
}

int i2c_bus_write8(uint8_t address, uint8_t reg, uint8_t value)
{
    return i2c_write(address, reg, I2C_MEMADD_SIZE_8BIT, &value, 1U);
}

int i2c_bus_read16(uint8_t address, uint16_t reg, uint16_t *value)
{
    uint8_t data[2];

    if (i2c_read(address, reg, I2C_MEMADD_SIZE_16BIT, data, sizeof(data)) != 0) {
        return -1;
    }
    *value = (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
    return 0;
}

int i2c_bus_write16(uint8_t address, uint16_t reg, uint16_t value)
{
    uint8_t data[2] = {(uint8_t)(value >> 8), (uint8_t)value};

    return i2c_write(address, reg, I2C_MEMADD_SIZE_16BIT, data, sizeof(data));
}
