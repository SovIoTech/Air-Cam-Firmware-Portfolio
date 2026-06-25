idf_component_register(SRCS "modem_driver.c"
                    INCLUDE_DIRS "include"
                    REQUIRES esp_driver_uart bsp_waveshare log driver)