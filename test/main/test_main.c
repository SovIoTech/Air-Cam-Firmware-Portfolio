#include <stdio.h>
#include <string.h>
#include "unity.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "test_fsm";

bool mock_camera_driver(bool success) {

    vTaskDelay(pdMS_TO_TICKS(500));
    return success;
}

bool mock_network_driver(bool success) {

    vTaskDelay(pdMS_TO_TICKS(2000));
    return success;
}

void test_fsm_happy_path(void) {

    int current_state = 0;

    ESP_LOGI(TAG, "testing normal flow...");

    TEST_ASSERT_EQUAL(0, current_state);
    current_state = 1;

    bool cam_result = mock_camera_driver(true);
    TEST_ASSERT_TRUE(cam_result);
    if (cam_result) current_state = 2;
    TEST_ASSERT_EQUAL(2, current_state);

    bool net_result = mock_network_driver(true);
    TEST_ASSERT_TRUE(net_result);
    if (net_result) current_state = 3;
    TEST_ASSERT_EQUAL(3, current_state);
}

void test_fsm_camera_failure(void) {
    int current_state = 1;

    ESP_LOGI(TAG, "testing camera failure...");

    bool cam_result = mock_camera_driver(false);
    TEST_ASSERT_FALSE(cam_result);

    if (!cam_result) current_state = 5;

    TEST_ASSERT_EQUAL(5, current_state);
}

void test_performance_budget(void) {
    ESP_LOGI(TAG, "measuring timing budgets...");

    int64_t start_time = esp_timer_get_time();

    mock_camera_driver(true);

    int64_t end_time = esp_timer_get_time();
    int64_t duration_ms = (end_time - start_time) / 1000;

    ESP_LOGI(TAG, "camera duration: %lld ms", duration_ms);

    TEST_ASSERT_INT_WITHIN(100, 500, duration_ms);
    TEST_ASSERT_LESS_THAN(1000, duration_ms);
}

void app_main(void) {

    vTaskDelay(pdMS_TO_TICKS(2000));

    UNITY_BEGIN();

    RUN_TEST(test_fsm_happy_path);
    RUN_TEST(test_fsm_camera_failure);
    RUN_TEST(test_performance_budget);

    UNITY_END();
}
