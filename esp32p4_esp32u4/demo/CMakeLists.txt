# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.22)

# vendor 驱动放在 Middlewares 下，显式登记为组件目录
set(EXTRA_COMPONENT_DIRS
    "components/Middlewares/esp_lcd_co6300"
    "components/Middlewares/esp_lcd_touch"
    "components/Middlewares/esp_lcd_touch_cst3530"
    "components/Middlewares/esp-serial-flasher"
    "components/Middlewares/esp_serial_slave_link"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
idf_build_set_property(MINIMAL_BUILD ON)
project(base_project)
