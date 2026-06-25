#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char *broker_url;
    char *client_id;
    char *username;
    char *password;
    int keepalive;
} modem_mqtt_config_t;

esp_err_t modem_init(void);

bool modem_check_alive(void);

bool send_at_wait(const char *cmd, const char *expected, int timeout_ms);

bool modem_mqtt_connect(modem_mqtt_config_t *config);

bool modem_mqtt_publish(const char *topic, uint8_t *data, size_t len, int qos);

void modem_stop(void);

#ifdef __cplusplus
}
#endif
