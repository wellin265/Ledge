set(src_dirs
    CORE
    BOARD
    TOKENS
    THEME
    FONT
    ICON
    FRAME
    GESTURE
    MATERIAL
    OVERLAY
    STATUSBAR
    PAGING
    PAGE
)

set(include_dirs
    CORE
    BOARD
    TOKENS
    THEME
    FONT
    ICON
    FRAME
    GESTURE
    MATERIAL
    OVERLAY
    STATUSBAR
    PAGING
    PAGE
)

set(requires
    lvgl
    esp_lvgl_port
    esp_psram
    esp_hw_support
    log
)

idf_component_register(SRC_DIRS ${src_dirs}
                       INCLUDE_DIRS ${include_dirs}
                       REQUIRES ${requires})

# 字体 binfont 与图标库内嵌进固件（本工程无 storage 分区），运行时从 Flash 映射符号拷入 PSRAM
set(ui_font_files
    uia_12_400.bin
    uia_12_500.bin
    uia_12_600.bin
    uia_14_400.bin
    uia_14_500.bin
    uia_14_600.bin
    uia_16_400.bin
    uia_16_500.bin
    uia_16_600.bin
    uia_22_400.bin
    uia_22_500.bin
    uia_22_600.bin
)
foreach(f ${ui_font_files})
    target_add_binary_data(${COMPONENT_LIB}
        "${CMAKE_CURRENT_LIST_DIR}/../../assets/ui/fonts/${f}" BINARY)
endforeach()
target_add_binary_data(${COMPONENT_LIB}
    "${CMAKE_CURRENT_LIST_DIR}/../../assets/ui/icons/icons.bin" BINARY)
