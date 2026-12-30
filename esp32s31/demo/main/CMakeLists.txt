idf_component_register(
    SRC_DIRS "."
             "APP/FREERTOS_DEMO"
             "APP/LCD_TEST"
             "APP/LCD_LVGL"
             "APP/VOICE_AGENT"
             "APP/UI_APP"
             "APP/UI_APP/PAGE_WORKBENCH"
             "APP/UI_APP/PAGE_PLAYING"
             "APP/UI_APP/PAGE_PROBE"
    INCLUDE_DIRS "."
                 "APP/FREERTOS_DEMO"
                 "APP/LCD_TEST"
                 "APP/LCD_LVGL"
                 "APP/VOICE_AGENT"
                 "APP/UI_APP"
                 "APP/UI_APP/PAGE_WORKBENCH"
                 "APP/UI_APP/PAGE_PLAYING"
                 "APP/UI_APP/PAGE_PROBE"
    PRIV_REQUIRES nvs_flash log esp_system spi_flash esp_hw_support esp_psram heap
                  esp_timer esp_lcd esp_lcd_touch lvgl esp_lvgl_port BSP UI
                  esp_driver_gpio
)

set(font_files
    ui_12_400_full.bin
    ui_12_500.bin
    ui_14_500.bin
    ui_14_600.bin
    ui_16_600.bin
    ui_22_600.bin
)
foreach(f ${font_files})
    target_add_binary_data(${COMPONENT_LIB}
        "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/${f}" BINARY)
endforeach()
