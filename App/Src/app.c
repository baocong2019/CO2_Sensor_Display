#include "app.h"

#include "scd40.h"
#include "ssd1315.h"
#include "temt6000.h"

#include <stdio.h>
#include <string.h>

#define APP_OLED_RETRY_MS          2000U
#define APP_SCD_RETRY_MS           2000U
#define APP_SCD_WAKE_DELAY_MS        30U
#define APP_SCD_STOP_DELAY_MS       500U
#define APP_SCD_POLL_MS             250U
#define APP_SCD_DATA_TIMEOUT_MS   15000U
#define APP_SCD_ERROR_LIMIT           3U
#define APP_LIGHT_PERIOD_MS         250U

/* 21 visible characters; extra room also keeps conservative printf checks quiet. */
#define APP_LINE_CHARS (SSD1315_TEXT_COLUMNS + 3U)

typedef enum
{
    APP_SCD_RETRY_WAIT = 0,
    APP_SCD_WAKE_WAIT,
    APP_SCD_STOP_WAIT,
    APP_SCD_WAIT_FIRST,
    APP_SCD_STREAMING
} app_scd_state_t;

static ssd1315_t s_oled;
static I2C_HandleTypeDef *s_oled_i2c;
static uint32_t s_oled_retry_ms;

static scd40_t s_scd40;
static scd40_measurement_t s_scd40_data;
static app_scd_state_t s_scd_state;
static uint32_t s_scd_next_ms;
static uint32_t s_scd_last_poll_ms;
static uint32_t s_scd_last_ok_ms;
static uint8_t s_scd_error_count;
static bool s_scd_detected;
static bool s_scd_retrying;
static bool s_scd_had_data;

static temt6000_t s_light;
static temt6000_sample_t s_light_data;
static uint32_t s_light_last_ms;
static bool s_light_valid;

static bool s_display_dirty;
static bool s_previous_lines_valid;
static char s_previous_lines[4][APP_LINE_CHARS];

static bool app_TimeReached(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline) >= 0;
}

static void app_Scd40ScheduleRetry(uint32_t now, bool failed)
{
    s_scd_state = APP_SCD_RETRY_WAIT;
    s_scd_next_ms = now + APP_SCD_RETRY_MS;
    s_scd_error_count = 0U;
    s_scd_had_data = false;
    s_scd_retrying = failed;
    s_display_dirty = true;
}

static void app_Scd40HandleError(uint32_t now)
{
    if (s_scd_error_count < APP_SCD_ERROR_LIMIT)
    {
        s_scd_error_count++;
    }

    if (s_scd_error_count >= APP_SCD_ERROR_LIMIT)
    {
        app_Scd40ScheduleRetry(now, true);
    }
}

/*
 * Non-blocking SCD40 bring-up and recovery state machine.
 *
 * Wake-up, stop and start have mandatory execution delays in the SCD4x
 * datasheet. Waiting with deadlines keeps the TEMT6000 display responsive.
 */
static void app_Scd40Service(uint32_t now)
{
    scd40_status_t status;
    bool data_ready = false;

    switch (s_scd_state)
    {
        case APP_SCD_RETRY_WAIT:
            if (!app_TimeReached(now, s_scd_next_ms))
            {
                return;
            }

            if (scd40_Probe(&s_scd40) != SCD40_OK)
            {
                s_scd_detected = false;
                s_scd_retrying = true;
                s_scd_had_data = false;
                s_scd_next_ms = now + APP_SCD_RETRY_MS;
                s_display_dirty = true;
                return;
            }

            s_scd_detected = true;

            /*
             * After an MCU-only reset, the sensor may still be measuring or
             * asleep. Wake-up can be NACKed when already awake; stop can be
             * NACKed when already idle, so both are best-effort here.
             */
            (void)scd40_WakeUp(&s_scd40);
            s_scd_state = APP_SCD_WAKE_WAIT;
            s_scd_next_ms = now + APP_SCD_WAKE_DELAY_MS;
            return;

        case APP_SCD_WAKE_WAIT:
            if (!app_TimeReached(now, s_scd_next_ms))
            {
                return;
            }

            (void)scd40_StopPeriodic(&s_scd40);
            s_scd_state = APP_SCD_STOP_WAIT;
            s_scd_next_ms = now + APP_SCD_STOP_DELAY_MS;
            return;

        case APP_SCD_STOP_WAIT:
            if (!app_TimeReached(now, s_scd_next_ms))
            {
                return;
            }

            status = scd40_StartPeriodic(&s_scd40);
            if (status != SCD40_OK)
            {
                app_Scd40ScheduleRetry(now, true);
                return;
            }

            s_scd_state = APP_SCD_WAIT_FIRST;
            s_scd_last_ok_ms = now;
            s_scd_last_poll_ms = now;
            s_scd_error_count = 0U;
            s_scd_had_data = false;
            s_scd_retrying = false;
            s_display_dirty = true;
            return;

        case APP_SCD_WAIT_FIRST:
        case APP_SCD_STREAMING:
            if ((now - s_scd_last_poll_ms) >= APP_SCD_POLL_MS)
            {
                s_scd_last_poll_ms = now;

                status = scd40_DataReady(&s_scd40, &data_ready);
                if (status != SCD40_OK)
                {
                    app_Scd40HandleError(now);
                }
                else if (data_ready)
                {
                    scd40_measurement_t measurement;

                    status = scd40_ReadMeasurement(&s_scd40, &measurement);
                    if (status == SCD40_OK)
                    {
                        s_scd40_data = measurement;
                        s_scd_had_data = true;
                        s_scd_state = APP_SCD_STREAMING;
                        s_scd_error_count = 0U;
                        s_scd_last_ok_ms = now;
                        s_display_dirty = true;
                    }
                    else
                    {
                        app_Scd40HandleError(now);
                    }
                }
            }

            if (((s_scd_state == APP_SCD_WAIT_FIRST) ||
                 (s_scd_state == APP_SCD_STREAMING)) &&
                ((now - s_scd_last_ok_ms) >= APP_SCD_DATA_TIMEOUT_MS))
            {
                app_Scd40ScheduleRetry(now, true);
            }
            return;

        default:
            app_Scd40ScheduleRetry(now, true);
            return;
    }
}

static void app_OledTryInit(uint32_t now)
{
    s_oled_retry_ms = now + APP_OLED_RETRY_MS;

    if (ssd1315_Init(&s_oled, s_oled_i2c))
    {
        s_previous_lines_valid = false;
        s_display_dirty = true;
    }
}

static void app_DrawCentered(uint8_t row, const char *text)
{
    uint8_t length = (uint8_t)strlen(text);
    uint8_t column;

    if (length > SSD1315_TEXT_COLUMNS)
    {
        length = SSD1315_TEXT_COLUMNS;
    }

    column = (uint8_t)((SSD1315_TEXT_COLUMNS - length) / 2U);
    ssd1315_DrawString(&s_oled, row, column, text);
}

static void app_Render(uint32_t now)
{
    char lines[4][APP_LINE_CHARS] = {0};
    uint8_t index;
    bool changed;

    if (!s_oled.ready || !s_display_dirty)
    {
        return;
    }

    if (s_scd_had_data)
    {
        int16_t temperature = s_scd40_data.temperature_c_x10;
        unsigned int humidity = s_scd40_data.humidity_rh_x10;

        (void)snprintf(lines[0],
                       sizeof(lines[0]),
                       "CO2: %u ppm",
                       (unsigned int)s_scd40_data.co2_ppm);

        if (temperature < 0)
        {
            unsigned int magnitude = (unsigned int)(-temperature);
            (void)snprintf(lines[1],
                           sizeof(lines[1]),
                           "T: -%u.%u C",
                           magnitude / 10U,
                           magnitude % 10U);
        }
        else
        {
            (void)snprintf(lines[1],
                           sizeof(lines[1]),
                           "T: %u.%u C",
                           (unsigned int)temperature / 10U,
                           (unsigned int)temperature % 10U);
        }

        (void)snprintf(lines[2],
                       sizeof(lines[2]),
                       "RH: %u.%u %%",
                       humidity / 10U,
                       humidity % 10U);
    }
    else
    {
        if (s_scd_retrying)
        {
            (void)snprintf(lines[0],
                           sizeof(lines[0]),
                           "%s",
                           s_scd_detected ? "SCD40: retrying"
                                          : "SCD40: not found");
        }
        else
        {
            (void)snprintf(lines[0],
                           sizeof(lines[0]),
                           "%s",
                           "SCD40: starting");
        }

        (void)snprintf(lines[1], sizeof(lines[1]), "%s", "T: --.- C");
        (void)snprintf(lines[2], sizeof(lines[2]), "%s", "RH: --.- %");
    }

    if (s_light_valid)
    {
        (void)snprintf(lines[3],
                       sizeof(lines[3]),
                       "ADC:%4u %4umV %3u%%",
                       (unsigned int)s_light_data.adc_raw,
                       (unsigned int)s_light_data.voltage_mv,
                       (unsigned int)s_light_data.light_percent);
    }
    else if (s_light.ready)
    {
        (void)snprintf(lines[3], sizeof(lines[3]), "%s", "ADC: read error");
    }
    else
    {
        (void)snprintf(lines[3], sizeof(lines[3]), "%s", "ADC: init error");
    }

    changed = !s_previous_lines_valid;
    for (index = 0U; index < 4U; index++)
    {
        if (strcmp(lines[index], s_previous_lines[index]) != 0)
        {
            changed = true;
        }
    }

    if (!changed)
    {
        s_display_dirty = false;
        return;
    }

    ssd1315_Clear(&s_oled);
    app_DrawCentered(0U, lines[0]);
    app_DrawCentered(2U, lines[1]);
    app_DrawCentered(4U, lines[2]);
    app_DrawCentered(6U, lines[3]);

    if (ssd1315_Flush(&s_oled))
    {
        memcpy(s_previous_lines, lines, sizeof(lines));
        s_previous_lines_valid = true;
        s_display_dirty = false;
    }
    else
    {
        s_previous_lines_valid = false;
        s_oled_retry_ms = now + APP_OLED_RETRY_MS;
        s_display_dirty = true;
    }
}

void App_Init(I2C_HandleTypeDef *scd40_i2c,
              I2C_HandleTypeDef *oled_i2c,
              ADC_HandleTypeDef *light_adc)
{
    uint32_t now = HAL_GetTick();

    s_oled_i2c = oled_i2c;
    s_oled.ready = false;
    s_oled_retry_ms = now;
    s_previous_lines_valid = false;
    s_display_dirty = true;

    scd40_InitHandle(&s_scd40, scd40_i2c);
    s_scd_state = APP_SCD_RETRY_WAIT;
    s_scd_next_ms = now;
    s_scd_last_poll_ms = now;
    s_scd_last_ok_ms = now;
    s_scd_error_count = 0U;
    s_scd_detected = false;
    s_scd_retrying = false;
    s_scd_had_data = false;
    memset(&s_scd40_data, 0, sizeof(s_scd40_data));

    s_light_valid = false;
    s_light_last_ms = now - APP_LIGHT_PERIOD_MS;
    memset(&s_light_data, 0, sizeof(s_light_data));
    (void)temt6000_Init(&s_light, light_adc);

    app_OledTryInit(now);
}

void App_Loop(void)
{
    uint32_t now = HAL_GetTick();

    if (!s_oled.ready && app_TimeReached(now, s_oled_retry_ms))
    {
        app_OledTryInit(now);
    }

    app_Scd40Service(now);

    if ((now - s_light_last_ms) >= APP_LIGHT_PERIOD_MS)
    {
        temt6000_sample_t sample;

        s_light_last_ms = now;
        if (temt6000_Read(&s_light, &sample))
        {
            s_light_data = sample;
            s_light_valid = true;
        }
        else
        {
            s_light_valid = false;
        }
        s_display_dirty = true;
    }

    app_Render(now);
}
