#include "temt6000.h"

#include <stddef.h>

#define TEMT6000_ADC_TIMEOUT_MS 3U

bool temt6000_Init(temt6000_t *device, ADC_HandleTypeDef *adc)
{
    if ((device == NULL) || (adc == NULL))
    {
        return false;
    }

    device->adc = adc;
    device->ready = false;

    if (HAL_ADCEx_Calibration_Start(adc) != HAL_OK)
    {
        return false;
    }

    device->ready = true;
    return true;
}

bool temt6000_Read(temt6000_t *device, temt6000_sample_t *sample)
{
    uint32_t sum = 0U;
    uint32_t average;
    uint8_t index;

    if ((device == NULL) || (sample == NULL) ||
        (device->adc == NULL) || !device->ready)
    {
        return false;
    }

    /*
     * The light module uses a relatively high-value load resistor. The ADC
     * channel is configured for 239.5 sampling cycles to charge the sample
     * capacitor fully. Average 16 conversions to suppress noise and 50 Hz
     * flicker from mains-powered lamps.
     */
    for (index = 0U; index < TEMT6000_SAMPLES_PER_READ; index++)
    {
        if (HAL_ADC_Start(device->adc) != HAL_OK)
        {
            (void)HAL_ADC_Stop(device->adc);
            return false;
        }

        if (HAL_ADC_PollForConversion(device->adc,
                                      TEMT6000_ADC_TIMEOUT_MS) != HAL_OK)
        {
            (void)HAL_ADC_Stop(device->adc);
            return false;
        }

        sum += HAL_ADC_GetValue(device->adc);
    }

    if (HAL_ADC_Stop(device->adc) != HAL_OK)
    {
        return false;
    }

    average = (sum + (TEMT6000_SAMPLES_PER_READ / 2U)) /
              TEMT6000_SAMPLES_PER_READ;
    sample->adc_raw = (uint16_t)average;
    sample->voltage_mv =
        (uint16_t)((average * TEMT6000_ADC_REFERENCE_MV +
                    (TEMT6000_ADC_FULL_SCALE_COUNTS / 2U)) /
                   TEMT6000_ADC_FULL_SCALE_COUNTS);
    sample->light_percent =
        (uint8_t)((average * 100UL +
                   (TEMT6000_ADC_FULL_SCALE_COUNTS / 2U)) /
                  TEMT6000_ADC_FULL_SCALE_COUNTS);

    return true;
}
