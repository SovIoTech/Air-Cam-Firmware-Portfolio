#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_sleep.h"
#include "sdkconfig.h"

#include "cloud_service.h"
#include "cam_hal.h"
#include "modem_driver.h"

#ifdef CONFIG_AIR_CAM_MODE_WIFI
    #include "esp_wifi.h"
    #include "esp_event.h"

    #define WIFI_SSID      CONFIG_AIR_CAM_WIFI_SSID
    #define WIFI_PASS      CONFIG_AIR_CAM_WIFI_PASS
#endif

#define SLEEP_DURATION_SEC  30
#define WIFI_TIMEOUT_MS     10000
#define APP_TASK_STACK_SIZE 8192

static const char *TAG = "main";
static bool is_wifi_connected = false;
RTC_DATA_ATTR static int boot_count = 0;

static camera_fb_t *frame_buffer = NULL;

typedef enum {
    STATE_INIT = 0,
    STATE_CAPTURE,
    STATE_CONNECT,
    STATE_UPLOAD,
    STATE_SHUTDOWN,
    STATE_ERROR
} app_state_t;

static app_state_t current_state = STATE_INIT;

void log_system_health(const char *context) {
    uint32_t free_heap = esp_get_free_heap_size();
    UBaseType_t stack_left = uxTaskGetStackHighWaterMark(NULL);
    ESP_LOGD(TAG, "[sys] %s | heap: %lu | stack left: %lu",
             context, (unsigned long)free_heap, (unsigned long)stack_left);
}

#ifdef CONFIG_AIR_CAM_MODE_WIFI
static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                                int32_t event_id, void* event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (current_state == STATE_CONNECT || current_state == STATE_UPLOAD) {
            ESP_LOGW(TAG, "wifi dropped, retrying...");
            is_wifi_connected = false;
            esp_wifi_connect();
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "got ip: " IPSTR, IP2STR(&event->ip_info.ip));
        is_wifi_connected = true;
    }
}

void wifi_init_sta(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, &instance_got_ip));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
            .threshold.authmode = WIFI_AUTH_OPEN,
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
}
#endif

bool run_camera_capture() {
    log_system_health("cam_start");

    ESP_LOGI(TAG, ">> [cam] initializing sensor...");
    if (cam_hal_init() != ESP_OK) {
        ESP_LOGE(TAG, "camera init failed");
        return false;
    }

    vTaskDelay(pdMS_TO_TICKS(500));

    ESP_LOGI(TAG, ">> [cam] capturing image...");
    frame_buffer = cam_hal_get_frame();

    if (!frame_buffer) {
        ESP_LOGE(TAG, "camera capture returned null");
        return false;
    }

    ESP_LOGI(TAG, ">> [cam] image buffered: %u bytes", (unsigned int)frame_buffer->len);
    log_system_health("cam_end");
    return true;
}

bool run_network_connect() {
    log_system_health("net_start");
    is_wifi_connected = false;

    #ifdef CONFIG_AIR_CAM_MODE_WIFI

        ESP_LOGI(TAG, ">> [net] connecting to wifi: %s", WIFI_SSID);
        wifi_init_sta();

        int retries = 0;
        while (!is_wifi_connected) {
            vTaskDelay(pdMS_TO_TICKS(100));
            retries++;
            if (retries > (WIFI_TIMEOUT_MS / 100)) {
                ESP_LOGE(TAG, "wifi timeout, aborting...");
                return false;
            }
        }
        return true;

    #else

        ESP_LOGI(TAG, ">> [net] lte mode selected (sim7670)");
        return true;
    #endif
}

bool run_azure_task() {
    log_system_health("cloud_start");

    if (!frame_buffer) {
        ESP_LOGE(TAG, "no image data to upload!");
        return false;
    }

    ESP_LOGI(TAG, ">> [cloud] starting service...");

    if (!cloud_service_init()) {
        ESP_LOGE(TAG, "failed to connect to cloud");
        return false;
    }

    bool result = cloud_service_publish(frame_buffer->buf, frame_buffer->len);

    if (!result) {
        ESP_LOGE(TAG, "critical: upload failed after retries");
    }

    cloud_service_stop();
    cam_hal_return_frame(frame_buffer);
    frame_buffer = NULL;

    log_system_health("cloud_end");
    return result;
}

void check_boot_reason() {
    esp_reset_reason_t reason = esp_reset_reason();
    switch (reason) {
        case ESP_RST_DEEPSLEEP:
            ESP_LOGI(TAG, ">> wake up from deep sleep (cycle #%d)", boot_count);
            break;
        case ESP_RST_POWERON:
            ESP_LOGI(TAG, ">> cold boot");
            boot_count = 0;
            break;
        case ESP_RST_PANIC:
            ESP_LOGW(TAG, ">> recovered from panic/crash");
            break;
        default:
            ESP_LOGI(TAG, ">> boot reason code: %d", reason);
            break;
    }
    boot_count++;
}

void app_task(void *arg) {
    ESP_LOGI(TAG, "=== air-cam firmware starting ===");

    while (1) {
        switch (current_state) {

            case STATE_INIT:
                ESP_LOGI(TAG, "--- state: init ---");
                current_state = STATE_CAPTURE;
                break;

            case STATE_CAPTURE:
                ESP_LOGI(TAG, "--- state: capture ---");
                if (run_camera_capture()) {
                    current_state = STATE_CONNECT;
                } else {
                    current_state = STATE_ERROR;
                }
                break;

            case STATE_CONNECT:
                ESP_LOGI(TAG, "--- state: connect ---");
                if (run_network_connect()) {
                    current_state = STATE_UPLOAD;
                } else {
                    current_state = STATE_ERROR;
                }
                break;

            case STATE_UPLOAD:
                ESP_LOGI(TAG, "--- state: upload ---");
                if (run_azure_task()) {
                    current_state = STATE_SHUTDOWN;
                } else {
                    current_state = STATE_ERROR;
                }
                break;

            case STATE_ERROR:
                ESP_LOGE(TAG, "!!! critical failure !!!");
                if (frame_buffer) {
                    cam_hal_return_frame(frame_buffer);
                    frame_buffer = NULL;
                }
                current_state = STATE_SHUTDOWN;
                break;

            case STATE_SHUTDOWN:
                ESP_LOGI(TAG, "--- state: shutdown ---");
                log_system_health("shutdown");

                ESP_LOGI(TAG, "sleeping for %d seconds...", SLEEP_DURATION_SEC);
                esp_sleep_enable_timer_wakeup(SLEEP_DURATION_SEC * 1000000ULL);
                esp_deep_sleep_start();
                break;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
    vTaskDelete(NULL);
}

void app_main(void)
{
    check_boot_reason();
    log_system_health("boot");

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    xTaskCreate(app_task, "app_task", APP_TASK_STACK_SIZE, NULL, 5, NULL);
}
