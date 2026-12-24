cmake_minimum_required(VERSION 3.20)
project(pix_ui_render LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
get_filename_component(PIX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE PATH "" FORCE)
add_subdirectory("${PIX_ROOT}/managed_components/lvgl__lvgl" lvgl)
set(PIX_BOARD "${PIX_ROOT}/main/boards/alientek/atk-dnesp32s3")
set(PIX_FONTS "${PIX_ROOT}/managed_components/78__xiaozhi-fonts")
set(PIX_QR "${PIX_ROOT}/managed_components/espressif2022__esp_emote_gfx/src/lib/qrcode")
add_executable(pix_ui_render render.cc
    "${PIX_BOARD}/pix_ui.cc" "${PIX_BOARD}/pix_ui_model.cc" "${PIX_BOARD}/pix_storage.cc"
    "${PIX_ROOT}/managed_components/espressif__cjson/cJSON/cJSON.c"
    "${PIX_FONTS}/src/cbin_font.c" "${PIX_FONTS}/src/font_noto_sans_basic_20_4.c"
    "${PIX_FONTS}/src/font_noto_sans_basic_30_4.c"
    "${PIX_FONTS}/src/font_material_symbols_20_4.c" "${PIX_QR}/qrcodegen.c")
target_include_directories(pix_ui_render PRIVATE "${PIX_BOARD}" "${PIX_ROOT}/main"
    "${PIX_ROOT}/main/display/lvgl_display"
    "${PIX_ROOT}/managed_components/espressif__cjson/cJSON" "${PIX_FONTS}/include" "${PIX_QR}")
target_link_libraries(pix_ui_render PRIVATE lvgl)
target_compile_definitions(pix_ui_render PRIVATE LV_LVGL_H_INCLUDE_SIMPLE)
