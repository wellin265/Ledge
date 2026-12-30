set(src_dirs
    MYIIC
    MYDSI
    MYLDO
    MYI2S
    LCD
    TOUCH
    AXP2101
    KEY
    SD
    CS43131
    MIC
)

set(include_dirs
    MYIIC
    MYDSI
    MYLDO
    MYI2S
    LCD
    TOUCH
    AXP2101
    KEY
    SD
    CS43131
    MIC
)

set(requires
    driver
    esp_driver_i2c
    esp_driver_i2s
    esp_driver_sdmmc
    esp_driver_gpio
    sdmmc
    fatfs
    esp_lcd
    esp_hw_support
    esp_lcd_touch
    esp_lcd_co6300
    esp_lcd_touch_cst3530
)

idf_component_register(SRC_DIRS ${src_dirs}
                       INCLUDE_DIRS ${include_dirs}
                       REQUIRES ${requires})
