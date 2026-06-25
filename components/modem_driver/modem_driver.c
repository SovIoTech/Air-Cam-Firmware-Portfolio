#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "bsp_pins.h"
#include "modem_driver.h"
#include "sdkconfig.h"
#include <sys/time.h>

static const char *TAG = "modem_driver";
static const int CMD_TIMEOUT = 5000;

static long get_network_time_seconds(void);

#define DEBUG_RAW_TALK       1

#ifndef CONFIG_AIR_CAM_SIMULATION_MODE
    static const int UART_NUM = UART_NUM_1;
    static const int BUF_SIZE = 2048;
    static bool s_uart_initialized = false;

    static void flush_buffer(void) {
        if (s_uart_initialized) {
            uart_flush_input(UART_NUM);
        }
    }
#endif

static void debug_raw(const char *prefix, const uint8_t *data, int len) {
    #ifdef DEBUG_RAW_TALK
        static char hex_buf[256];
        static char ascii_buf[128];

        int print_len = len > 60 ? 60 : len;
        hex_buf[0] = '\0';
        ascii_buf[0] = '\0';

        for (int i = 0; i < print_len; i++) {
            char tmp[4];
            snprintf(tmp, sizeof(tmp), "%02X ", data[i]);
            strcat(hex_buf, tmp);

            char ch = (data[i] >= 32 && data[i] < 127) ? (char)data[i] : '.';
            char tmp_a[2] = {ch, '\0'};
            strcat(ascii_buf, tmp_a);
        }
        ESP_LOGI(TAG, "%s [%d]: %s | %s", prefix, len, hex_buf, ascii_buf);
    #endif
}

bool send_at_wait(const char *cmd, const char *expected, int timeout_ms) {
    #ifdef CONFIG_AIR_CAM_SIMULATION_MODE
        if (cmd) ESP_LOGI(TAG, "[sim] >> cmd: %s", cmd);
        vTaskDelay(pdMS_TO_TICKS(50));
        return true;
    #else
        if (!s_uart_initialized) {
            ESP_LOGE(TAG, "uart not init");
            return false;
        }

        flush_buffer();

        if (cmd != NULL) {
            ESP_LOGI(TAG, "cmd: %s", cmd);
            uart_write_bytes(UART_NUM, cmd, strlen(cmd));
            uart_write_bytes(UART_NUM, "\r\n", 2);
        }

        uint8_t *data = (uint8_t *)malloc(BUF_SIZE);
        if (!data) return false;

        int total_len = 0;
        bool found = false;
        TickType_t start = xTaskGetTickCount();

        while ((xTaskGetTickCount() - start) < pdMS_TO_TICKS(timeout_ms)) {
            int len = uart_read_bytes(UART_NUM, data + total_len, BUF_SIZE - 1 - total_len, pdMS_TO_TICKS(100));
            if (len > 0) {
                total_len += len;
                data[total_len] = 0;

                #ifdef DEBUG_RAW_TALK
                    debug_raw("rx", data + total_len - len, len);
                #endif

                if (expected && strstr((char *)data, expected) != NULL) {
                    found = true;
                    break;
                }
                if (strstr((char *)data, "OK") != NULL && !expected) {
                    found = true;
                    break;
                }
                if (strstr((char *)data, "ERROR") != NULL) {
                    ESP_LOGW(TAG, "modem error response");
                    break;
                }
            }
        }

        free(data);
        return found;
    #endif
}

bool send_at_capture(const char *cmd, char *out_buf, int buf_len, int timeout_ms) {
    uart_write_bytes(UART_NUM_1, cmd, strlen(cmd));
    uart_write_bytes(UART_NUM_1, "\r\n", 2);

    int len = uart_read_bytes(UART_NUM_1, (uint8_t*)out_buf, buf_len - 1, pdMS_TO_TICKS(timeout_ms));
    if (len > 0) {
        out_buf[len] = 0;
        return true;
    }
    return false;
}

static bool modem_setup_network(void) {
    #ifndef CONFIG_AIR_CAM_SIMULATION_MODE
        ESP_LOGI(TAG, "configuring network...");
        send_at_wait("AT+HTTPTERM", "OK", 1000);

        send_at_wait("AT+CGNSSPWR=0", "OK", 2000);

        if (!send_at_wait("AT+CPIN?", "READY", 5000)) {
            ESP_LOGW(TAG, "sim not ready");
        }

        send_at_wait("AT+CREG=2", "OK", 3000);
        get_network_time_seconds();

        send_at_wait("AT+CGDCONT=1,\"IP\",\"cbc135\"", "OK", 3000);

        bool registered = false;
        for (int i = 0; i < 20; i++) {
            if (send_at_wait("AT+CREG?", "OK", 2000)) {
                registered = true;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(2000));
        }

        if (registered) {
            send_at_wait("AT+CGACT=1,1", "OK", 10000);
        }

        return registered;
    #else
        return true;
    #endif
}

esp_err_t modem_init(void) {
    #ifdef CONFIG_AIR_CAM_SIMULATION_MODE
        ESP_LOGW(TAG, "simulated modem init");
        return ESP_OK;
    #else

        gpio_config_t io_conf = {
            .pin_bit_mask = (1ULL << MODEM_PWR_PIN),
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&io_conf);

        gpio_set_level(MODEM_PWR_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(1000));
        gpio_set_level(MODEM_PWR_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(1500));
        gpio_set_level(MODEM_PWR_PIN, 0);

        vTaskDelay(pdMS_TO_TICKS(5000));

        uart_config_t uart_config = {
            .baud_rate = MODEM_BAUD,
            .data_bits = UART_DATA_8_BITS,
            .parity    = UART_PARITY_DISABLE,
            .stop_bits = UART_STOP_BITS_1,
            .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
            .source_clk = UART_SCLK_DEFAULT,
        };

        ESP_ERROR_CHECK(uart_driver_install(UART_NUM, BUF_SIZE * 2, 0, 0, NULL, 0));
        ESP_ERROR_CHECK(uart_param_config(UART_NUM, &uart_config));
        ESP_ERROR_CHECK(uart_set_pin(UART_NUM, MODEM_TX_PIN, MODEM_RX_PIN,
                                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

        s_uart_initialized = true;
        ESP_LOGI(TAG, "uart init @ %d baud", MODEM_BAUD);

        vTaskDelay(pdMS_TO_TICKS(100));
        uart_write_bytes(UART_NUM, "AT\r\n", 4);
        vTaskDelay(pdMS_TO_TICKS(100));

        modem_setup_network();
        return ESP_OK;
    #endif
}

bool modem_check_alive(void) {
    return send_at_wait("AT", "OK", 1000);
}

static long get_network_time_seconds(void) {
    char response[128];
    if (send_at_capture("AT+CCLK?", response, sizeof(response), 2000)) {
        int yy, mm, dd, hr, min, sec, tz;

        char *start = strstr(response, "+CCLK: \"");
        if (start && sscanf(start, "+CCLK: \"%d/%d/%d,%d:%d:%d%d\"",
                           &yy, &mm, &dd, &hr, &min, &sec, &tz) >= 6) {

            struct tm tm = {0};
            tm.tm_year = (yy + 2000) - 1900;
            tm.tm_mon = mm - 1;
            tm.tm_mday = dd;
            tm.tm_hour = hr;
            tm.tm_min = min;
            tm.tm_sec = sec;

            time_t t = mktime(&tm);

            t -= (tz * 15 * 60);

            struct timeval now = { .tv_sec = t };
            settimeofday(&now, NULL);

            ESP_LOGI(TAG, "Auto-Sync Success: 20%02d-%02d-%02d %02d:%02d:%02d UTC",
                     yy, mm, dd, hr, min, sec);
        }
    }
    return (long)time(NULL);
}

bool modem_mqtt_connect(modem_mqtt_config_t *config) {
    if (!config) return false;

    send_at_wait("AT+CMQTTSTART", "OK", CMD_TIMEOUT);

    char cmd[128];
    snprintf(cmd, sizeof(cmd), "AT+CMQTTACCQ=0,\"%s\",0", config->client_id);
    send_at_wait(cmd, "OK", CMD_TIMEOUT);

    snprintf(cmd, sizeof(cmd), "AT+CMQTTCONNECT=0,\"%s\",%d,1",
             config->broker_url, config->keepalive);

    ESP_LOGI(TAG, "mqtt connecting...");
    if (!send_at_wait(cmd, "+CMQTTCONNECT: 0,0", 30000)) {
        ESP_LOGE(TAG, "mqtt connect failed");
        return false;
    }

    ESP_LOGI(TAG, "mqtt connected");
    return true;
}

bool modem_mqtt_publish(const char *topic, uint8_t *data, size_t len, int qos) {
    char cmd[64];

    snprintf(cmd, sizeof(cmd), "AT+CMQTTTOPIC=0,%d", (int)strlen(topic));
    if (!send_at_wait(cmd, ">", CMD_TIMEOUT)) return false;
    if (!send_at_wait(topic, "OK", CMD_TIMEOUT)) return false;

    snprintf(cmd, sizeof(cmd), "AT+CMQTTPAYLOAD=0,%d", (int)len);
    if (!send_at_wait(cmd, ">", CMD_TIMEOUT)) return false;

    ESP_LOGI(TAG, "streaming %d bytes...", (int)len);

    #ifdef CONFIG_AIR_CAM_SIMULATION_MODE
        vTaskDelay(pdMS_TO_TICKS(50));
    #else
        if (s_uart_initialized) {
            uart_write_bytes(UART_NUM, (const char*)data, len);
        }
    #endif

    if (!send_at_wait(NULL, "OK", CMD_TIMEOUT)) {
        ESP_LOGE(TAG, "payload reject");
        return false;
    }

    snprintf(cmd, sizeof(cmd), "AT+CMQTTPUB=0,%d,60", qos);
    return send_at_wait(cmd, "+CMQTTPUB: 0,0", 10000);
}

void modem_stop(void) {
    ESP_LOGI(TAG, "stopping modem services...");
    if (!send_at_wait("AT+CMQTTDISC=0,120", "+CMQTTDISC: 0,0", 2000)) {
        ESP_LOGD(TAG, "MQTT already disconnected or not in use");
    }
    send_at_wait("AT+CMQTTREL=0", "OK", 2000);
    send_at_wait("AT+CMQTTSTOP", "OK", 2000);
    send_at_wait("AT+HTTPTERM", "OK", 2000);
}
