cmake_minimum_required(VERSION 3.16)
# Ridgeback, standalone: the game with the board to itself (no LVGL, no
# Glimdock). Lives in an esp-mosaico-vibe workspace's projects/ folder;
# MOSAICO_UTILS_ROOT in the environment names another esp-mosaico-utils checkout.
if(DEFINED ENV{MOSAICO_UTILS_ROOT})
    set(MOSAICO_UTILS_ROOT "$ENV{MOSAICO_UTILS_ROOT}")
else()
    set(MOSAICO_UTILS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../submodule/esp-mosaico-utils")
endif()
get_filename_component(MOSAICO_UTILS_ROOT "${MOSAICO_UTILS_ROOT}" REALPATH)
if(NOT SDKCONFIG)
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
if(NOT SDKCONFIG_DEFAULTS)
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.application.defaults")
endif()
list(APPEND EXTRA_COMPONENT_DIRS "${MOSAICO_UTILS_ROOT}/mosaico-tools/components/esp_mosaico_app_recovery")
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/mosaico_idf_project.cmake")
# Keep the build machine's paths out of the firmware's __FILE__.
idf_build_set_property(COMPILE_OPTIONS "-fmacro-prefix-map=${MOSAICO_UTILS_ROOT}=esp-mosaico-utils" APPEND)
project(ridgeback VERSION 0.2.0)
# The board keeps its retained bootloader: the template one stays out of the build.
if(TARGET bootloader)
    set_property(TARGET bootloader PROPERTY EXCLUDE_FROM_ALL TRUE)
endif()
include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/system_update.cmake")
