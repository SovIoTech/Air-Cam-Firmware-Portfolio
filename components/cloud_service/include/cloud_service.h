#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool cloud_service_init(void);

bool cloud_service_publish(uint8_t *image_data, size_t len);

void cloud_service_stop(void);

#ifdef __cplusplus
}
#endif
