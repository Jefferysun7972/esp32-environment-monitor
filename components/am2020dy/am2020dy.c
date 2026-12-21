/*
 * AM2020DY I2C Driver Implementation
 *
 * Uses centralized I2C manager for bus access.
 * Protocol: Cubic AM2020DY V0.5 specification
 */

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "i2c_manager.h"
#include "am2020dy.h"

static const char *TAG = "am2020dy";

#define AM2020DY_PRODUCT_NAME_FRAME_LEN   12
#define AM2020DY_MEASUREMENT_FRAME_LEN    26
#define AM2020DY_RESPONSE_DELAY_MS        100
#define AM2020DY_I2C_TIMEOUT_MS           200
#define AM2020DY_MAX_RETRY                3
#define AM2020DY_RETRY_DELAY_MS           200

static uint8_t am2020dy_checksum(const uint8_t *data, size_t len)
{
    uint16_t sum = 0;
    for (size_t i = 0; i < len; i++) {
        sum += data[i];
    }
    return (uint8_t)(0x100 - (sum & 0xFF));
}

static esp_err_t am2020dy_send_command(i2c_master_dev_handle_t dev_handle, uint8_t cmd)
{
    uint8_t tx_buf[4];
    tx_buf[0] = AM2020DY_FRAME_HEAD;
    tx_buf[1] = 0x01;
    tx_buf[2] = cmd;
    tx_buf[3] = am2020dy_checksum(tx_buf, 3);

    return i2c_master_transmit(dev_handle, tx_buf, sizeof(tx_buf), AM2020DY_I2C_TIMEOUT_MS);
}

static esp_err_t am2020dy_read_frame(i2c_master_dev_handle_t dev_handle,
                                     uint8_t *buf, size_t frame_len)
{
    esp_err_t err = i2c_master_receive(dev_handle, buf, frame_len, AM2020DY_I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read %u-byte frame: %s", (unsigned)frame_len, esp_err_to_name(err));
        return err;
    }
    if (buf[0] != AM2020DY_FRAME_HEAD_RSP) {
        ESP_LOGE(TAG, "Invalid frame head: 0x%02X", buf[0]);
        return ESP_ERR_INVALID_RESPONSE;
    }
    if ((size_t)buf[1] + 3 != frame_len) {
        ESP_LOGE(TAG, "Frame length mismatch: len_field=0x%02X, read %u bytes",
                 buf[1], (unsigned)frame_len);
        return ESP_ERR_INVALID_SIZE;
    }
    if (am2020dy_checksum(buf, frame_len - 1) != buf[frame_len - 1]) {
        ESP_LOGE(TAG, "Checksum mismatch (calc=0x%02X, recv=0x%02X)",
                 am2020dy_checksum(buf, frame_len - 1), buf[frame_len - 1]);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t am2020dy_init(i2c_master_dev_handle_t *out_dev_handle)
{
    i2c_master_bus_handle_t bus_handle = i2c_manager_get_bus_handle();
    if (bus_handle == NULL) {
        ESP_LOGE(TAG, "Failed to get I2C bus handle");
        return ESP_FAIL;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AM2020DY_SLAVE_ADDR,
        .scl_speed_hz = 100000,
    };

    esp_err_t err = i2c_master_bus_add_device(bus_handle, &dev_cfg, out_dev_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add AM2020DY device: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "AM2020DY device handle created (addr: 0x%02X)", AM2020DY_SLAVE_ADDR);
    return ESP_OK;
}

esp_err_t am2020dy_read_product_name(i2c_master_dev_handle_t dev_handle)
{
    for (int attempt = 1; attempt <= AM2020DY_MAX_RETRY; attempt++) {
        esp_err_t err = am2020dy_send_command(dev_handle, AM2020DY_CMD_READ_PRODUCT_NAME);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to send product name command (attempt %d/%d): %s",
                     attempt, AM2020DY_MAX_RETRY, esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(AM2020DY_RETRY_DELAY_MS));
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(AM2020DY_RESPONSE_DELAY_MS));

        uint8_t rx_buf[AM2020DY_PRODUCT_NAME_FRAME_LEN] = {0};
        err = am2020dy_read_frame(dev_handle, rx_buf, sizeof(rx_buf));
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to read product name (attempt %d/%d): %s",
                     attempt, AM2020DY_MAX_RETRY, esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(AM2020DY_RETRY_DELAY_MS));
            continue;
        }

        ESP_LOG_BUFFER_HEX_LEVEL(TAG, rx_buf, sizeof(rx_buf), ESP_LOG_INFO);

        char model[17] = {0};
        int n = 0;
        for (size_t i = 3; i < sizeof(rx_buf) - 1 && n < (int)sizeof(model) - 1; i++) {
            if (rx_buf[i] >= 0x20 && rx_buf[i] <= 0x7E) {
                model[n++] = (char)rx_buf[i];
            }
        }
        model[n] = '\0';

        ESP_LOGI(TAG, "Product name: %s (frame_len=%u, len_field=0x%02X)",
                 model, (unsigned)sizeof(rx_buf), rx_buf[1]);
        return ESP_OK;
    }
    return ESP_FAIL;
}

static bool am2020dy_measurement_values_valid(uint16_t tvoc, uint16_t no2,
                                              uint16_t pm1_0, uint16_t pm2_5,
                                              uint16_t pm10, int16_t temp_raw,
                                              uint16_t hum_raw, uint16_t hcho)
{
    if (tvoc == 0xFFFF || no2 == 0xFFFF || hum_raw == 0xFFFF || hcho == 0xFFFF) {
        return false;
    }
    if (pm1_0 == 0xFFFF || pm2_5 == 0xFFFF || pm10 == 0xFFFF) {
        return false;
    }
    if (temp_raw == (int16_t)0x7FFF || temp_raw == (int16_t)0x8000 || temp_raw == (int16_t)0xFFFF) {
        return false;
    }
    return true;
}

esp_err_t am2020dy_read_measurement(i2c_master_dev_handle_t dev_handle, am2020dy_data_t *out_data)
{
    uint8_t rx_buf[AM2020DY_MEASUREMENT_FRAME_LEN] = {0};

    for (int attempt = 1; attempt <= AM2020DY_MAX_RETRY; attempt++) {
        esp_err_t err = am2020dy_send_command(dev_handle, AM2020DY_CMD_READ_MEASUREMENT);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to send measurement command (attempt %d/%d): %s",
                     attempt, AM2020DY_MAX_RETRY, esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(AM2020DY_RETRY_DELAY_MS));
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(AM2020DY_RESPONSE_DELAY_MS));

        err = am2020dy_read_frame(dev_handle, rx_buf, sizeof(rx_buf));
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to read measurement (attempt %d/%d): %s",
                     attempt, AM2020DY_MAX_RETRY, esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(AM2020DY_RETRY_DELAY_MS));
            continue;
        }

        ESP_LOG_BUFFER_HEX_LEVEL(TAG, rx_buf, sizeof(rx_buf), ESP_LOG_INFO);

        uint16_t tvoc     = ((uint16_t)rx_buf[3]  << 8) | rx_buf[4];
        uint16_t no2      = ((uint16_t)rx_buf[5]  << 8) | rx_buf[6];
        uint16_t pm1_0    = ((uint16_t)rx_buf[7]  << 8) | rx_buf[8];
        uint16_t pm2_5    = ((uint16_t)rx_buf[9]  << 8) | rx_buf[10];
        uint16_t pm10     = ((uint16_t)rx_buf[11] << 8) | rx_buf[12];
        int16_t  temp_raw = (int16_t)(((uint16_t)rx_buf[13] << 8) | rx_buf[14]);
        uint16_t hum_raw  = ((uint16_t)rx_buf[15] << 8) | rx_buf[16];
        uint16_t hcho     = ((uint16_t)rx_buf[21] << 8) | rx_buf[22];

        if (!am2020dy_measurement_values_valid(tvoc, no2, pm1_0, pm2_5, pm10,
                                               temp_raw, hum_raw, hcho)) {
            ESP_LOGW(TAG, "Measurement frame contains invalid (0xFFFF) values (attempt %d/%d)",
                     attempt, AM2020DY_MAX_RETRY);
            vTaskDelay(pdMS_TO_TICKS(AM2020DY_RETRY_DELAY_MS));
            continue;
        }

        if (out_data) {
            out_data->tvoc        = tvoc;
            out_data->no2         = no2;
            out_data->pm1_0       = pm1_0;
            out_data->pm2_5       = pm2_5;
            out_data->pm10        = pm10;
            out_data->hcho        = hcho;
            out_data->temperature = (temp_raw - 500) / 10.0f;
            out_data->humidity    = hum_raw / 10.0f;
        }
        return ESP_OK;
    }
    return ESP_FAIL;
}