# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
idf_build_set_property(MINIMAL_BUILD ON)
project(s31_lcd)

# AXS15231B QSPI 需要大端 RGB565：开启 LVGL 软件渲染直接输出 RGB565_SWAPPED，
# 免除 flush 前后的整屏字节交换及 DMA 读取期间改写缓冲的风险。
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_definitions(${lvgl_lib} PRIVATE LV_DRAW_SW_SUPPORT_RGB565_SWAPPED=1)
