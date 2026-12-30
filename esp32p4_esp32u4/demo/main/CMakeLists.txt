# 将 U4 ESSL 合并镜像转成 C 数组，供需要时经 UART 烧录 U4 使用（默认仅 eFuse 只读检查不烧录）
include(${CMAKE_CURRENT_LIST_DIR}/../components/Middlewares/esp-serial-flasher/examples/common/bin2array.cmake)
create_resources(${CMAKE_CURRENT_LIST_DIR}/../u4_fw ${CMAKE_CURRENT_BINARY_DIR}/u4_fw_bin.c)

idf_component_register(
    SRC_DIRS "."
             "APP/FREERTOS_DEMO"
             "APP/LCD_TOUCH_DEMO"
             "APP/U4_ESSL_DEMO"
             "APP/PERIPH_DEMO"
             "APP/BOARD_UI"
             "APP/PLAYER"
             "APP/USB_MSC"
    INCLUDE_DIRS "."
                 "APP/FREERTOS_DEMO"
                 "APP/LCD_TOUCH_DEMO"
                 "APP/U4_ESSL_DEMO"
                 "APP/PERIPH_DEMO"
                 "APP/BOARD_UI"
                 "APP/PLAYER"
                 "APP/USB_MSC"
    PRIV_REQUIRES nvs_flash log spi_flash esp_system heap esp_psram BSP
                  esp-serial-flasher esp_serial_slave_link sdmmc esp_driver_sdmmc fatfs
                  esp_wifi esp_netif esp_event
                  esp_driver_uart esp_driver_gpio esp_timer
                  esp_tinyusb esp_audio_codec esp_blockdev
)

target_sources(${COMPONENT_LIB} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/u4_fw_bin.c)
