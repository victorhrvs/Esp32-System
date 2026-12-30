cmake_minimum_required(VERSION 3.16)

list(APPEND EXTRA_COMPONENT_DIRS
    "../apps"
    "../components/core"
    "../components/services"
    "../components/drivers"
    "../components/bench"
    "../components"
    "../managed_components"
)

set(TEST_COMPONENTS "core storage_service bluetooth wifi ota_service phone_sync system_hal esp_bsp supermini_bench app_clock app_obd2 app_trackpad app_twitch app_youtube" CACHE STRING "List of components to test" FORCE)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(esp32s3_unit_test)
