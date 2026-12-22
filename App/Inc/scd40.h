#ifndef APP_SCD40_H
#define APP_SCD40_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

#include <stdbool.h>
#include <stdint.h>

#define SCD40_I2C_ADDRESS_7BIT 0x62U

typedef struct
{
    I2C_HandleTypeDef *i2c;
    uint8_t address; /* 7-bit I2C address. */
    bool present;
} scd40_t;

typedef struct
{
    uint16_t co2_ppm;
    int16_t temperature_c_x10;  /* Degrees Celsius, scaled by 10. */
    uint16_t humidity_rh_x10;   /* Percent RH, scaled by 10. */
} scd40_measurement_t;

typedef enum
{
    SCD40_OK = 0,
    SCD40_ERR_ARGUMENT,
    SCD40_ERR_I2C,
    SCD40_ERR_CRC,
    SCD40_ERR_NOT_READY
} scd40_status_t;

void scd40_InitHandle(scd40_t *device, I2C_HandleTypeDef *i2c);

/* Check that the sensor acknowledges its fixed 7-bit address 0x62. */
scd40_status_t scd40_Probe(scd40_t *device);

/*
 * Commands below use the default 5-second periodic measurement mode.
 * scd40_WakeUp() and scd40_StopPeriodic() are best-effort recovery commands:
 * the sensor may not acknowledge a command that is not applicable.
 */
scd40_status_t scd40_WakeUp(scd40_t *device);
scd40_status_t scd40_StopPeriodic(scd40_t *device);
scd40_status_t scd40_StartPeriodic(scd40_t *device);
scd40_status_t scd40_DataReady(scd40_t *device, bool *ready);
scd40_status_t scd40_ReadMeasurement(scd40_t *device,
                                     scd40_measurement_t *measurement);

/* Sensirion CRC-8: polynomial 0x31, initial value 0xFF, no final XOR. */
uint8_t scd40_Crc8(const uint8_t *data, uint16_t length);

#ifdef __cplusplus
}
#endif

#endif /* APP_SCD40_H */
