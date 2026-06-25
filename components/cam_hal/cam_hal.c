#include "cam_hal.h"
#include "bsp_pins.h"
#include "esp_log.h"
#include "esp_system.h"
#include "sdkconfig.h"

#ifdef CONFIG_AIR_CAM_SIMULATION_MODE
    #include "../../main/test_image.h"
#endif

static const char *tag = "cam_hal";

esp_err_t cam_hal_init(void) {
    #ifdef CONFIG_AIR_CAM_SIMULATION_MODE
        ESP_LOGW(tag, "[sim] camera hardware init bypassed");

        ESP_LOGI(tag, "[sim] using test_image.h for mock data");

        return ESP_OK;
    #else

        camera_config_t config = {
            .ledc_channel = LEDC_CHANNEL_0,
            .ledc_timer   = LEDC_TIMER_0,

            .pin_d0 = CAM_PIN_D0,
            .pin_d1 = CAM_PIN_D1,
            .pin_d2 = CAM_PIN_D2,
            .pin_d3 = CAM_PIN_D3,
            .pin_d4 = CAM_PIN_D4,
            .pin_d5 = CAM_PIN_D5,
            .pin_d6 = CAM_PIN_D6,
            .pin_d7 = CAM_PIN_D7,

            .pin_xclk     = CAM_PIN_XCLK,
            .pin_pclk     = CAM_PIN_PCLK,
            .pin_vsync    = CAM_PIN_VSYNC,
            .pin_href     = CAM_PIN_HREF,
            .pin_sccb_sda = CAM_PIN_SIOD,
            .pin_sccb_scl = CAM_PIN_SIOC,

            .pin_pwdn  = CAM_PIN_PWDN,
            .pin_reset = CAM_PIN_RESET,

            .xclk_freq_hz = 20000000,
            .pixel_format = PIXFORMAT_JPEG,

            .frame_size = FRAMESIZE_VGA,
            .jpeg_quality = 25,
            .fb_count = 2,
            .fb_location = CAMERA_FB_IN_PSRAM,
            .grab_mode = CAMERA_GRAB_WHEN_EMPTY,
        };

        esp_err_t err = esp_camera_init(&config);
        if (err != ESP_OK) {
            ESP_LOGE(tag, "camera init failed with error 0x%x", err);

            if (err == ESP_ERR_NOT_FOUND) {

                ESP_LOGE(tag, "check hardware: ensure dip switch 'cam' is set to on");
            }
            return err;
        }

        sensor_t *s = esp_camera_sensor_get();
        if (s != NULL) {
            ESP_LOGI(tag, "sensor detected: pid=0x%x", s->id.PID);
        } else {
            ESP_LOGE(tag, "driver init passed but sensor is null");
            return ESP_FAIL;
        }

        ESP_LOGI(tag, "camera subsystem initialized");
        return ESP_OK;
    #endif
}

camera_fb_t* cam_hal_get_frame(void) {
    #ifdef CONFIG_AIR_CAM_SIMULATION_MODE
        ESP_LOGI(tag, "[sim] capturing frame from test_image.h...");

        camera_fb_t *fb = (camera_fb_t *)malloc(sizeof(camera_fb_t));
        if (!fb) {
            ESP_LOGE(tag, "[sim] failed to alloc fb struct");
            return NULL;
        }

        fb->buf = (uint8_t *)malloc(test_image_len);
        if (!fb->buf) {
            ESP_LOGE(tag, "[sim] failed to alloc fb buffer");
            free(fb);
            return NULL;
        }

        memcpy(fb->buf, test_image_data, test_image_len);

        fb->len = test_image_len;
        fb->width = 640;
        fb->height = 480;
        fb->format = PIXFORMAT_JPEG;
        fb->timestamp = (struct timeval){0, 0};

        return fb;
    #else

        camera_fb_t *fb = esp_camera_fb_get();

        if (!fb) {
            ESP_LOGE(tag, "frame capture failed (timeout or dma error)");
            return NULL;
        }

        ESP_LOGI(tag, "frame captured: %u bytes, %dx%d",
                 (unsigned int)fb->len, fb->width, fb->height);

        return fb;
    #endif
}

void cam_hal_return_frame(camera_fb_t *fb) {
    #ifdef CONFIG_AIR_CAM_SIMULATION_MODE

        if (fb) {
            if (fb->buf) free(fb->buf);
            free(fb);
        }
    #else

        if (fb) {
            esp_camera_fb_return(fb);
        }
    #endif
}
