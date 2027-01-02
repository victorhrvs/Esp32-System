cmake_minimum_required(VERSION 3.16)
project(system_pc_sim C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE PATH "Path to lv_conf.h" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../managed_components/lvgl__lvgl" "${CMAKE_CURRENT_BINARY_DIR}/lvgl_build")

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

set(EMBEDDED_SOURCES
    "${REPO_ROOT}/components/core/src/app_manager.c"
    "${REPO_ROOT}/components/core/src/screen_power.c"
    "${REPO_ROOT}/components/core/src/power_guard.c"
    "${REPO_ROOT}/components/core/src/power_telemetry.c"
    "${REPO_ROOT}/components/core/src/auto_rotate.c"
    "${REPO_ROOT}/components/core/src/hid_input.c"
    "${REPO_ROOT}/components/core/src/ui_fonts.c"
    "${REPO_ROOT}/components/core/src/fonts/ui_font_latin1_10.c"
    "${REPO_ROOT}/components/core/src/fonts/ui_font_latin1_12.c"
    "${REPO_ROOT}/components/core/src/fonts/ui_font_latin1_14.c"
    "${REPO_ROOT}/components/core/src/fonts/ui_font_latin1_16.c"
    "${REPO_ROOT}/components/core/src/ui_flex_list.c"
    "${REPO_ROOT}/components/core/src/ui_theme.c"
    "${REPO_ROOT}/components/core/src/ui_keyboard.c"
    "${REPO_ROOT}/components/core/src/ui_status_bar.c"
    "${REPO_ROOT}/components/core/src/shell_ui.c"
    "${REPO_ROOT}/components/core/src/launcher_screen.c"
    "${REPO_ROOT}/components/core/src/system_info_screen.c"
    "${REPO_ROOT}/components/core/src/settings_screen.c"
    "${REPO_ROOT}/components/core/src/bt_config_screen.c"
    "${REPO_ROOT}/components/core/src/rotation_screen.c"
    "${REPO_ROOT}/components/core/src/theme_screen.c"
    "${REPO_ROOT}/components/core/src/advanced_settings_screen.c"
    "${REPO_ROOT}/components/core/src/wifi_config_screen.c"
    "${REPO_ROOT}/components/core/src/ble_scan_screen.c"
    "${REPO_ROOT}/components/core/src/ota_screen.c"
    "${REPO_ROOT}/components/core/src/github_ota_screen.c"
    "${REPO_ROOT}/components/core/src/wifi_log_screen.c"
    "${REPO_ROOT}/components/core/src/sd_log_screen.c"
    "${REPO_ROOT}/components/drivers/system_hal/src/system_hal.c"
    "${REPO_ROOT}/components/services/storage_service/src/storage_service.c"
    "${REPO_ROOT}/components/services/storage_service/src/system_config_storage.c"
    "${REPO_ROOT}/components/services/storage_service/src/sd_log_service.c"
    "${REPO_ROOT}/components/services/bluetooth/src/ble_service.c"
    "${REPO_ROOT}/components/services/wifi/src/wifi_service.c"
    "${REPO_ROOT}/components/services/phone_sync/src/phone_sync.c"
    "${REPO_ROOT}/components/services/ota_service/src/ota_service.c"
    "${REPO_ROOT}/components/services/ota_service/src/ota_github.c"
    "${REPO_ROOT}/apps/app_clock/src/clock_logic.c"
    "${REPO_ROOT}/apps/app_clock/src/clock_storage.c"
    "${REPO_ROOT}/apps/app_clock/src/app_clock.c"
    "${REPO_ROOT}/apps/app_obd2/src/obd_storage.c"
    "${REPO_ROOT}/apps/app_obd2/src/efficiency_model.c"
    "${REPO_ROOT}/apps/app_obd2/src/obd_reader.c"
    "${REPO_ROOT}/apps/app_obd2/src/obd_logger.c"
    "${REPO_ROOT}/apps/app_obd2/src/obd_dash_screen.c"
    "${REPO_ROOT}/apps/app_obd2/src/obd_efficiency_screen.c"
    "${REPO_ROOT}/apps/app_obd2/src/obd_speed_screen.c"
    "${REPO_ROOT}/apps/app_obd2/src/obd_settings_screen.c"
    "${REPO_ROOT}/apps/app_obd2/src/app_obd2.c"
    "${REPO_ROOT}/apps/app_trackpad/src/trackpad_storage.c"
    "${REPO_ROOT}/apps/app_trackpad/src/trackpad_engine.c"
    "${REPO_ROOT}/apps/app_trackpad/src/trackpad_screen.c"
    "${REPO_ROOT}/apps/app_trackpad/src/trackpad_settings_screen.c"
    "${REPO_ROOT}/apps/app_trackpad/src/app_trackpad.c"
    "${REPO_ROOT}/apps/app_twitch/src/twitch_irc.c"
    "${REPO_ROOT}/apps/app_twitch/src/twitch_storage.c"
    "${REPO_ROOT}/apps/app_twitch/src/twitch_client.c"
    "${REPO_ROOT}/apps/app_twitch/src/twitch_screens.c"
    "${REPO_ROOT}/apps/app_twitch/src/app_twitch.c"
    "${REPO_ROOT}/apps/app_youtube/src/youtube_proto.c"
    "${REPO_ROOT}/apps/app_youtube/src/youtube_storage.c"
    "${REPO_ROOT}/apps/app_youtube/src/youtube_client.c"
    "${REPO_ROOT}/apps/app_youtube/src/youtube_screens.c"
    "${REPO_ROOT}/apps/app_youtube/src/app_youtube.c"
)

add_executable(system_pc_sim
    src/main.c
    src/pc_display.c
    src/pc_hid_input.c
    src/pc_mem_tracker.c
    src/pc_mocks.c
    src/pc_ble_bridge.c
    "${REPO_ROOT}/components/bench/supermini_bench/src/supermini_bench_proto.c"
    ${EMBEDDED_SOURCES}
)

set_source_files_properties(${EMBEDDED_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/src/pc_mem_intercept.h"
)

target_include_directories(system_pc_sim PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/shims"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${REPO_ROOT}/components/core/include"
    "${REPO_ROOT}/components/drivers/system_hal/include"
    "${REPO_ROOT}/components/services/storage_service/include"
    "${REPO_ROOT}/components/services/bluetooth/include"
    "${REPO_ROOT}/components/services/wifi/include"
    "${REPO_ROOT}/components/services/phone_sync/include"
    "${REPO_ROOT}/components/services/ota_service/include"
    "${REPO_ROOT}/components/bench/supermini_bench/include"
    "${REPO_ROOT}/apps/app_clock/include"
    "${REPO_ROOT}/apps/app_obd2/include"
    "${REPO_ROOT}/apps/app_trackpad/include"
    "${REPO_ROOT}/apps/app_twitch/include"
    "${REPO_ROOT}/apps/app_youtube/include"
)

target_compile_definitions(system_pc_sim PRIVATE
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
    LV_CONF_INCLUDE_SIMPLE
    PC_SIMULATOR=1
)

target_compile_options(system_pc_sim PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
)

target_link_libraries(system_pc_sim PRIVATE
    lvgl
    gdi32
    user32
    comctl32
    imm32
    winmm
    ws2_32
    m
)
