#include "cloud_service.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "driver/uart.h"
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "mbedtls/md.h"
#include "mbedtls/base64.h"

#ifdef CONFIG_AIR_CAM_MODE_LTE
    #include "modem_driver.h"
    static bool lte_connected = false;
#else
    #include "esp_wifi.h"
    #include "mqtt_client.h"
    static esp_mqtt_client_handle_t wifi_client = NULL;
    static bool wifi_connected = false;
#endif

static const char *TAG = "cloud_service";

#define HUB_NAME   CONFIG_AIR_CAM_AZURE_HUB_NAME
#define DEVICE_ID  CONFIG_AIR_CAM_AZURE_DEVICE_ID
#define BROKER_URL CONFIG_AIR_CAM_AZURE_HUB_NAME ".azure-devices.net"

const char* DEVICE_KEY = "YOUR_AZURE_DEVICE_SAS_KEY_BASE64";

static char g_host_name[128];
static char g_container_name[64];
static char g_blob_name[128];
static char g_sas_token[256];
static char g_correlation_id[128];

void generate_azure_sas_token(char *token_out, size_t max_len) {
    long now = time(NULL);

    if (now < 1000000) now = 1770280557;

    long expiry = now + 2592000;

    char raw_uri[256];
    snprintf(raw_uri, sizeof(raw_uri), "%s/devices/%s", BROKER_URL, DEVICE_ID);

    char quoted_uri[256];
    int k = 0;
    for (int i = 0; raw_uri[i]; i++) {
        if (raw_uri[i] == '/') { strcpy(&quoted_uri[k], "%2F"); k += 3; }
        else { quoted_uri[k++] = raw_uri[i]; }
    }
    quoted_uri[k] = '\0';

    char sign_key_str[300];
    int sign_len = sprintf(sign_key_str, "%s\n%ld", quoted_uri, expiry);

    uint8_t hmac_res[32];
    uint8_t decoded_key[64];
    size_t key_out_len;
    mbedtls_base64_decode(decoded_key, sizeof(decoded_key), &key_out_len,
                          (const uint8_t*)DEVICE_KEY, strlen(DEVICE_KEY));

    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
    mbedtls_md_hmac_starts(&ctx, decoded_key, key_out_len);
    mbedtls_md_hmac_update(&ctx, (const uint8_t*)sign_key_str, sign_len);
    mbedtls_md_hmac_finish(&ctx, hmac_res);
    mbedtls_md_free(&ctx);

    char sig_b64[128];
    size_t sig_len_b64;
    mbedtls_base64_encode((uint8_t*)sig_b64, sizeof(sig_b64), &sig_len_b64, hmac_res, 32);

    char quoted_sig[128];
    int j = 0;
    for (int i = 0; i < sig_len_b64; i++) {
        if (sig_b64[i] == '+') { strcpy(&quoted_sig[j], "%2B"); j += 3; }
        else if (sig_b64[i] == '/') { strcpy(&quoted_sig[j], "%2F"); j += 3; }
        else if (sig_b64[i] == '=') { strcpy(&quoted_sig[j], "%3D"); j += 3; }
        else { quoted_sig[j++] = sig_b64[i]; }
    }
    quoted_sig[j] = '\0';

    snprintf(token_out, max_len, "SharedAccessSignature sr=%s&sig=%s&se=%ld",
             quoted_uri, quoted_sig, expiry);
}

static void parse_json_value(const char *json, const char *key, char *dest, size_t dest_size) {
    char search_key[64];
    snprintf(search_key, sizeof(search_key), "\"%s\":", key);

    char *start = strstr(json, search_key);
    if (start) {
        start = strchr(start, ':');
        if (start) {
            start = strchr(start, '\"');
            if (start) {
                start++;
                char *end = strchr(start, '\"');
                if (end) {
                    size_t len = end - start;
                    if (len >= dest_size) len = dest_size - 1;
                    strncpy(dest, start, len);
                    dest[len] = '\0';
                }
            }
        }
    }
}

#ifdef CONFIG_AIR_CAM_MODE_LTE

static bool step1_request_sas_uri(void) {
    char current_token[768];
    char cmd[1024];
    char response_buf[2048];
    const char *blob_name_json = "{\"blobName\": \"test_image.jpg\"}";

    ESP_LOGI(TAG, "--- step 1: requesting sas uri ---");

    generate_azure_sas_token(current_token, sizeof(current_token));

    if (!send_at_wait("AT+HTTPINIT", "OK", 5000)) return false;

    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"URL\",\"https://%s/devices/%s/files?api-version=2021-04-12\"",
             BROKER_URL, DEVICE_ID);
    send_at_wait(cmd, "OK", 5000);

    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"USERDATA\",\"Authorization: %s\"", current_token);
    send_at_wait(cmd, "OK", 3000);
    send_at_wait("AT+HTTPPARA=\"CONTENT\",\"application/json\"", "OK", 3000);

    snprintf(cmd, sizeof(cmd), "AT+HTTPDATA=%d,5000", strlen(blob_name_json));
    if (send_at_wait(cmd, "DOWNLOAD", 5000)) {
        uart_write_bytes(UART_NUM_1, blob_name_json, strlen(blob_name_json));
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    if (!send_at_wait("AT+HTTPACTION=1", "+HTTPACTION: 1,200", 25000)) {
        ESP_LOGE(TAG, "step 1 failed");
        send_at_wait("AT+HTTPTERM", "OK", 3000);
        return false;
    }

    send_at_wait("AT+HTTPREAD", "OK", 5000);

    send_at_wait("AT+HTTPTERM", "OK", 3000);
    return true;
}

static bool step2_upload_to_blob(uint8_t *data, size_t len) {
    char cmd[1024];

    const char *verified_upload_url = "https://YOUR-BLOB-ACCOUNT.blob.core.windows.net/aircam-images/AirCam/test_image.jpg?YOUR_BLOB_SAS_QUERY";

    ESP_LOGI(TAG, "--- step 2: uploading to blob ---");

    if (!send_at_wait("AT+HTTPINIT", "OK", 5000)) return false;

    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"URL\",\"%s\"", verified_upload_url);
    send_at_wait(cmd, "OK", 5000);

    send_at_wait("AT+HTTPPARA=\"USERDATA\",\"x-ms-blob-type: BlockBlob\"", "OK", 3000);
    send_at_wait("AT+HTTPPARA=\"CONTENT\",\"image/jpeg\"", "OK", 3000);

    snprintf(cmd, sizeof(cmd), "AT+HTTPDATA=%d,15000", (int)len);
    if (send_at_wait(cmd, "DOWNLOAD", 5000)) {

        size_t sent = 0;
        const size_t chunk_size = 512;
        while (sent < len) {
            size_t to_send = (len - sent) > chunk_size ? chunk_size : (len - sent);
            uart_write_bytes(UART_NUM_1, data + sent, to_send);
            sent += to_send;
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }

    bool success = send_at_wait("AT+HTTPACTION=4", "+HTTPACTION: 4,201", 35000);

    send_at_wait("AT+HTTPTERM", "OK", 3000);
    return success;
}

static bool step3_notify_completion(void) {
    char current_token[768];
    char cmd[1024];

    const char *body_fmt = "{\"correlationId\": \"YOUR_AZURE_UPLOAD_CORRELATION_ID\", \"isSuccess\": true, \"statusCode\": 200, \"statusDescription\": \"uploaded\"}";

    ESP_LOGI(TAG, "--- step 3: notifying hub ---");

    generate_azure_sas_token(current_token, sizeof(current_token));

    if (!send_at_wait("AT+HTTPINIT", "OK", 5000)) return false;

    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"URL\",\"https://%s/devices/%s/files/notifications?api-version=2021-04-12\"",
             BROKER_URL, DEVICE_ID);
    send_at_wait(cmd, "OK", 5000);

    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"USERDATA\",\"Authorization: %s\"", current_token);
    send_at_wait(cmd, "OK", 3000);
    send_at_wait("AT+HTTPPARA=\"CONTENT\",\"application/json\"", "OK", 3000);

    snprintf(cmd, sizeof(cmd), "AT+HTTPDATA=%d,5000", strlen(body_fmt));
    if (send_at_wait(cmd, "DOWNLOAD", 5000)) {
        uart_write_bytes(UART_NUM_1, body_fmt, strlen(body_fmt));
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    bool success = send_at_wait("AT+HTTPACTION=1", "+HTTPACTION: 1,204", 15000);

    send_at_wait("AT+HTTPTERM", "OK", 3000);
    return success;
}

static bool lte_perform_file_upload(uint8_t *data, size_t len) {
    if (!step1_request_sas_uri()) return false;

    if (!step2_upload_to_blob(data, len)) return false;

    return step3_notify_completion();
}

#endif

#ifdef CONFIG_AIR_CAM_MODE_WIFI
static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
    if (event_id == MQTT_EVENT_CONNECTED) {
        wifi_connected = true;
        ESP_LOGI(TAG, "wifi mqtt connected");
    } else if (event_id == MQTT_EVENT_DISCONNECTED) {
        wifi_connected = false;
        ESP_LOGI(TAG, "wifi mqtt disconnected");
    }
}
#endif

static bool wifi_mqtt_connect(void) {
    #ifdef CONFIG_AIR_CAM_MODE_WIFI
    esp_mqtt_client_config_t cfg = {0};
    char uri[256];
    char username[256];
    char sas_token[768];

    generate_azure_sas_token(sas_token, sizeof(sas_token));

    snprintf(username, sizeof(username), "%s/%s/?api-version=2018-06-30", BROKER_URL, DEVICE_ID);
    snprintf(uri, sizeof(uri), "mqtts://%s:8883", BROKER_URL);

    cfg.broker.address.uri = uri;
    cfg.credentials.username = username;
    cfg.credentials.client_id = DEVICE_ID;
    cfg.credentials.authentication.password = sas_token;

    wifi_client = esp_mqtt_client_init(&cfg);
    esp_mqtt_client_register_event(wifi_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(wifi_client);

    int retries = 30;
    while (!wifi_connected && retries--) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    return wifi_connected;
    #else
    return false;
    #endif
}

bool cloud_service_init(void) {
    ESP_LOGI(TAG, "cloud service init");
    #ifdef CONFIG_AIR_CAM_MODE_LTE
        if (modem_init() != ESP_OK) return false;
        if (!modem_check_alive()) return false;
        lte_connected = true;
        return true;
    #else
        return wifi_mqtt_connect();
    #endif
}

bool cloud_service_publish(uint8_t *image_data, size_t len) {
    #ifdef CONFIG_AIR_CAM_MODE_LTE
        if (!lte_connected) return false;

        return lte_perform_file_upload(image_data, len);
    #else
        if (!wifi_connected || !wifi_client) return false;
        int msg_id = esp_mqtt_client_publish(wifi_client, "devices/" DEVICE_ID "/messages/events/", (char *)image_data, len, 1, 0);
        return (msg_id != -1);
    #endif
}

void cloud_service_stop(void) {
    #ifdef CONFIG_AIR_CAM_MODE_LTE
        if (lte_connected) {
            modem_stop();
            lte_connected = false;
        }
    #else
        if (wifi_client) {
            esp_mqtt_client_stop(wifi_client);
            esp_mqtt_client_destroy(wifi_client);
            wifi_client = NULL;
            wifi_connected = false;
        }
    #endif
    ESP_LOGI(TAG, "cloud service stopped");
}
