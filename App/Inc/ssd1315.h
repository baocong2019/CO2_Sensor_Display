#ifndef APP_SSD1315_H
#define APP_SSD1315_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

#include <stdbool.h>
#include <stdint.h>

#define SSD1315_WIDTH            128U
#define SSD1315_HEIGHT           64U
#define SSD1315_PAGE_COUNT       (SSD1315_HEIGHT / 8U)
#define SSD1315_FRAMEBUFFER_SIZE (SSD1315_WIDTH * SSD1315_PAGE_COUNT)
#define SSD1315_TEXT_COLUMNS     (SSD1315_WIDTH / 6U)
#define SSD1315_TEXT_ROWS        SSD1315_PAGE_COUNT

typedef struct
{
    I2C_HandleTypeDef *i2c;
    uint8_t address; /* 7-bit I2C address: 0x3C or 0x3D. */
    bool ready;

    /*
     * Byte 0 is the SSD1315 I2C data control byte (0x40). The remaining
     * 1024 bytes are the visible 128x64 pixel framebuffer.
     */
    uint8_t tx_buffer[1U + SSD1315_FRAMEBUFFER_SIZE];
} ssd1315_t;

/*
 * Probe 0x3C and 0x3D, initialize a 128x64 SSD1315-compatible panel and
 * clear the display. Returns true only after all I2C transfers succeed.
 */
bool ssd1315_Init(ssd1315_t *device, I2C_HandleTypeDef *i2c);

void ssd1315_Clear(ssd1315_t *device);

/*
 * Draw an ASCII string using a 5x7 font in one 8-pixel-high page.
 * row is 0..7 (top to bottom), column is 0..20 (left to right).
 * Call ssd1315_Clear() first when replacing a longer line.
 */
void ssd1315_DrawString(ssd1315_t *device,
                        uint8_t row,
                        uint8_t column,
                        const char *text);

/* Send the complete framebuffer to the panel. */
bool ssd1315_Flush(ssd1315_t *device);

#ifdef __cplusplus
}
#endif

#endif /* APP_SSD1315_H */
