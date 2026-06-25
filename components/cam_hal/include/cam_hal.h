#pragma once

#include "esp_err.h"
#include "esp_camera.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t cam_hal_init(void);

camera_fb_t* cam_hal_get_frame(void);

void cam_hal_return_frame(camera_fb_t *fb);

#ifdef __cplusplus
}
#endif
