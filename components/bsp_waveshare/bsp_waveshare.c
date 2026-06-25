#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "bsp_pins.h"

static const char *TAG = "MODEM";
#define BUF_SIZE 1024

void modem_init(void) {
    uart_config_t uart_config = {
        .baud_rate = MODEM_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_1, BUF_SIZE * 2, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_1, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_1, MODEM_TX_PIN, MODEM_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    ESP_LOGI(TAG, "UART initialized on TX:%d RX:%d", MODEM_TX_PIN, MODEM_RX_PIN);
}

bool send_at_cmd(const char* cmd, const char* expected_resp, int timeout_ms) {

    uart_flush_input(UART_NUM_1);

    uart_write_bytes(UART_NUM_1, cmd, strlen(cmd));
    uart_write_bytes(UART_NUM_1, "\r\n", 2);

    ESP_LOGI(TAG, "CMD: %s", cmd);

    uint8_t *data = (uint8_t *) malloc(BUF_SIZE);
    int len = uart_read_bytes(UART_NUM_1, data, BUF_SIZE - 1, pdMS_TO_TICKS(timeout_ms));

    bool success = false;
    if (len > 0) {
        data[len] = 0;

        if (strstr((char*)data, expected_resp) != NULL) {
            success = true;
        }
    } else {
        ESP_LOGW(TAG, "TIMEOUT waiting for %s", expected_resp);
    }

    free(data);
    return success;
}

bool modem_connect_cloud(void) {
    ESP_LOGI(TAG, "Starting MQTT Service...");

    if (!send_at_cmd("AT+CMQTTSTART", "OK", 2000)) {

        send_at_cmd("AT+CMQTTSTOP", "OK", 1000);
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (!send_at_cmd("AT+CMQTTSTART", "OK", 2000)) return false;
    }

    if (!send_at_cmd("AT+CMQTTACCQ=0,\"AirCam-Client\",0", "OK", 2000)) return false;

    if (!send_at_cmd("AT+CMQTTCONNECT=0,\"tcp://mqtt.easyiothings.com\",20,1", "OK", 10000)) return false;

    ESP_LOGI(TAG, "Modem Connected to Cloud!");
    return true;
}

bool modem_publish_image(const char* topic, uint8_t* data, size_t len) {
    char cmd_buffer[64];

    snprintf(cmd_buffer, sizeof(cmd_buffer), "AT+CMQTTTOPIC=0,%d", strlen(topic));
    if (!send_at_cmd(cmd_buffer, ">", 1000)) return false;
    if (!send_at_cmd(topic, "OK", 1000)) return false;

    snprintf(cmd_buffer, sizeof(cmd_buffer), "AT+CMQTTPAYLOAD=0,%d", len);
    if (!send_at_cmd(cmd_buffer, ">", 1000)) return false;

    uart_write_bytes(UART_NUM_1, (const char*)data, len);

    vTaskDelay(pdMS_TO_TICKS(500));

    if (!send_at_cmd("AT+CMQTTPUB=0,0,60", "+CMQTTPUB: 0,0", 5000)) return false;

    return true;
}
