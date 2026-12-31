set(src_dirs
    MYSPI
    MYIIC
    LCD
    TOUCH
    AXP2101
    SD
    MYI2S
    MIC
    CAMERA
    WIFI
    BT
)

set(include_dirs
    MYSPI
    MYIIC
    LCD
    TOUCH
    AXP2101
    SD
    MYI2S
    MIC
    CAMERA
    WIFI
    BT
)

set(requires
    driver
    esp_driver_ledc
    esp_lcd
    esp_lcd_touch
    esp_lcd_axs15231b
    esp_driver_i2s
    esp_driver_cam
    esp_cam_sensor
    esp_sccb_intf
    esp_driver_sdmmc
    sdmmc
    fatfs
    esp_wifi
    esp_event
    esp_netif
    bt
    log
    esp_driver_gpio
    heap
    freertos
)

idf_component_register(SRC_DIRS ${src_dirs}
                       INCLUDE_DIRS ${include_dirs}
                       REQUIRES ${requires})
