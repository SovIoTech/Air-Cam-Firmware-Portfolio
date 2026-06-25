idf_component_register(SRCS "cloud_service.c"
                    INCLUDE_DIRS "include"
                    REQUIRES modem_driver mqtt esp_wifi)