cmake_minimum_required(VERSION 3.20)
project(rma_ui_render LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
get_filename_component(RMA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE PATH "" FORCE)
add_subdirectory("${RMA_ROOT}/managed_components/lvgl__lvgl" lvgl)
set(RMA_BOARD "${RMA_ROOT}/main/boards/alientek/atk-dnesp32s3")
set(RMA_FONTS "${RMA_ROOT}/managed_components/78__xiaozhi-fonts")
set(RMA_QR "${RMA_ROOT}/managed_components/espressif2022__esp_emote_gfx/src/lib/qrcode")
add_executable(rma_ui_render render.cc
    "${RMA_BOARD}/rma_ui.cc" "${RMA_BOARD}/rma_ui_model.cc" "${RMA_BOARD}/rma_storage.cc"
    "${RMA_ROOT}/managed_components/espressif__cjson/cJSON/cJSON.c"
    "${RMA_FONTS}/src/cbin_font.c" "${RMA_FONTS}/src/font_noto_sans_basic_20_4.c"
    "${RMA_FONTS}/src/font_noto_sans_basic_30_4.c"
    "${RMA_FONTS}/src/font_material_symbols_20_4.c" "${RMA_QR}/qrcodegen.c")
target_include_directories(rma_ui_render PRIVATE "${RMA_BOARD}" "${RMA_ROOT}/main"
    "${RMA_ROOT}/main/display/lvgl_display"
    "${RMA_ROOT}/managed_components/espressif__cjson/cJSON" "${RMA_FONTS}/include" "${RMA_QR}")
target_link_libraries(rma_ui_render PRIVATE lvgl)
target_compile_definitions(rma_ui_render PRIVATE LV_LVGL_H_INCLUDE_SIMPLE)
