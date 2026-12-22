#include "scd40.h"

#include <stddef.h>

#define SCD40_I2C_TIMEOUT_MS 50U
#define SCD40_MAX_RESPONSE_WORDS 3U

#define SCD40_CMD_START_PERIODIC_MEASUREMENT 0x21B1U
#define SCD40_CMD_STOP_PERIODIC_MEASUREMENT  0x3F86U
#define SCD40_CMD_GET_DATA_READY_STATUS      0xE4B8U
#define SCD40_CMD_READ_MEASUREMENT           0xEC05U
#define SCD40_CMD_WAKE_UP                    0x36F6U

static scd40_status_t scd40_SendCommand(scd40_t *device, uint16_t command)
{
    uint8_t tx[2];
    HAL_StatusTypeDef status;

    if ((device == NULL) || (device->i2c == NULL))
    {
        return SCD40_ERR_ARGUMENT;
    }

    tx[0] = (uint8_t)(command >> 8);
    tx[1] = (uint8_t)(command & 0x00FFU);
    status = HAL_I2C_Master_Transmit(device->i2c,
                                     (uint16_t)((uint16_t)device->address << 1),
                                     tx,
                                     (uint16_t)sizeof(tx),
                                     SCD40_I2C_TIMEOUT_MS);
    return (status == HAL_OK) ? SCD40_OK : SCD40_ERR_I2C;
}

/*
 * Read 16-bit big-endian words. Every word is followed by one CRC byte.
 */
static scd40_status_t scd40_ReadWords(scd40_t *device,
                                     uint16_t *words,
                                     uint8_t word_count)
{
    uint8_t rx[SCD40_MAX_RESPONSE_WORDS * 3U];
    uint8_t index;
    HAL_StatusTypeDef status;

    if ((device == NULL) || (words == NULL) ||
        (word_count == 0U) || (word_count > SCD40_MAX_RESPONSE_WORDS))
    {
        return SCD40_ERR_ARGUMENT;
    }

    status = HAL_I2C_Master_Receive(device->i2c,
                                    (uint16_t)((uint16_t)device->address << 1),
                                    rx,
                                    (uint16_t)((uint16_t)word_count * 3U),
                                    SCD40_I2C_TIMEOUT_MS);
    if (status != HAL_OK)
    {
        return SCD40_ERR_I2C;
    }

    for (index = 0U; index < word_count; index++)
    {
        const uint8_t *word_rx = &rx[(uint16_t)index * 3U];

        if (scd40_Crc8(word_rx, 2U) != word_rx[2])
        {
            return SCD40_ERR_CRC;
        }

        words[index] = (uint16_t)(((uint16_t)word_rx[0] << 8) |
                                  (uint16_t)word_rx[1]);
    }

    return SCD40_OK;
}

static scd40_status_t scd40_CommandAndReadWords(scd40_t *device,
                                                uint16_t command,
                                                uint16_t *words,
                                                uint8_t word_count)
{
    scd40_status_t status;

    status = scd40_SendCommand(device, command);
    if (status != SCD40_OK)
    {
        return status;
    }

    return scd40_ReadWords(device, words, word_count);
}

void scd40_InitHandle(scd40_t *device, I2C_HandleTypeDef *i2c)
{
    if (device == NULL)
    {
        return;
    }

    device->i2c = i2c;
    device->address = SCD40_I2C_ADDRESS_7BIT;
    device->present = false;
}

scd40_status_t scd40_Probe(scd40_t *device)
{
    HAL_StatusTypeDef status;

    if ((device == NULL) || (device->i2c == NULL))
    {
        return SCD40_ERR_ARGUMENT;
    }

    status = HAL_I2C_IsDeviceReady(device->i2c,
                                   (uint16_t)((uint16_t)device->address << 1),
                                   2U,
                                   20U);
    device->present = (status == HAL_OK);
    return device->present ? SCD40_OK : SCD40_ERR_I2C;
}

scd40_status_t scd40_WakeUp(scd40_t *device)
{
    return scd40_SendCommand(device, SCD40_CMD_WAKE_UP);
}

scd40_status_t scd40_StopPeriodic(scd40_t *device)
{
    return scd40_SendCommand(device, SCD40_CMD_STOP_PERIODIC_MEASUREMENT);
}

scd40_status_t scd40_StartPeriodic(scd40_t *device)
{
    return scd40_SendCommand(device, SCD40_CMD_START_PERIODIC_MEASUREMENT);
}

scd40_status_t scd40_DataReady(scd40_t *device, bool *ready)
{
    uint16_t status_word;
    scd40_status_t status;

    if (ready == NULL)
    {
        return SCD40_ERR_ARGUMENT;
    }

    status = scd40_CommandAndReadWords(device,
                                       SCD40_CMD_GET_DATA_READY_STATUS,
                                       &status_word,
                                       1U);
    if (status == SCD40_OK)
    {
        /* Bits 10:0 are non-zero when a new measurement is available. */
        *ready = ((status_word & 0x07FFU) != 0U);
    }

    return status;
}

scd40_status_t scd40_ReadMeasurement(scd40_t *device,
                                     scd40_measurement_t *measurement)
{
    uint16_t words[3];
    scd40_status_t status;
    uint32_t temperature_scaled;
    uint32_t humidity_scaled;

    if (measurement == NULL)
    {
        return SCD40_ERR_ARGUMENT;
    }

    status = scd40_CommandAndReadWords(device,
                                       SCD40_CMD_READ_MEASUREMENT,
                                       words,
                                       3U);
    if (status != SCD40_OK)
    {
        return status;
    }

    /*
     * Conversions from the SCD4x datasheet:
     *   T(C)   = -45 + 175 * raw_temperature / 65536
     *   RH(%)  = 100 * raw_humidity / 65536
     * Keep one decimal digit using integer arithmetic only.
     */
    temperature_scaled = ((uint32_t)words[1] * 1750UL + 32768UL) / 65536UL;
    measurement->temperature_c_x10 =
        (int16_t)((int16_t)temperature_scaled - 450);

    humidity_scaled = ((uint32_t)words[2] * 1000UL + 32768UL) / 65536UL;
    measurement->humidity_rh_x10 = (uint16_t)humidity_scaled;
    measurement->co2_ppm = words[0];

    return SCD40_OK;
}

uint8_t scd40_Crc8(const uint8_t *data, uint16_t length)
{
    uint8_t crc = 0xFFU;
    uint16_t index;
    uint8_t bit;

    if (data == NULL)
    {
        return crc;
    }

    for (index = 0U; index < length; index++)
    {
        crc ^= data[index];
        for (bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 0x80U) != 0U)
            {
                crc = (uint8_t)((uint8_t)(crc << 1) ^ 0x31U);
            }
            else
            {
                crc = (uint8_t)(crc << 1);
            }
        }
    }

    return crc;
}
