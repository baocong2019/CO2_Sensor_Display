#ifndef APP_TEMT6000_H
#define APP_TEMT6000_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

#include <stdbool.h>
#include <stdint.h>

#define TEMT6000_ADC_FULL_SCALE_COUNTS 4095U
#define TEMT6000_ADC_REFERENCE_MV       3300U
#define TEMT6000_SAMPLES_PER_READ       16U

typedef struct
{
    ADC_HandleTypeDef *adc;
    bool ready;
} temt6000_t;

typedef struct
{
    uint16_t adc_raw;      /* Averaged 12-bit conversion result, 0..4095. */
    uint16_t voltage_mv;   /* Approximate voltage using a 3300 mV reference. */
    uint8_t light_percent; /* ADC span percentage, NOT calibrated lux. */
} temt6000_sample_t;

bool temt6000_Init(temt6000_t *device, ADC_HandleTypeDef *adc);
bool temt6000_Read(temt6000_t *device, temt6000_sample_t *sample);

#ifdef __cplusplus
}
#endif

#endif /* APP_TEMT6000_H */
