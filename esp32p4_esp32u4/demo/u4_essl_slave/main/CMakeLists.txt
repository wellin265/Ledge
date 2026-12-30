idf_component_register(SRCS "main.c"
                            "sdio_link.c"
                    PRIV_REQUIRES nvs_flash esp_driver_sdio esp_wifi esp_netif esp_event
                    INCLUDE_DIRS ".")
