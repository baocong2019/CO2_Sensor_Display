#ifndef APP_APP_H
#define APP_APP_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

/*
 * Sensor-display application:
 *   I2C1 (PB6/PB7)  -> SCD40
 *   I2C2 (PB10/PB11) -> SSD1315 OLED
 *   ADC1_IN0 (PA0)   -> TEMT6000 output
 */
void App_Init(I2C_HandleTypeDef *scd40_i2c,
              I2C_HandleTypeDef *oled_i2c,
              ADC_HandleTypeDef *light_adc);
void App_Loop(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_APP_H */
