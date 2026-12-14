if(CAMERA_EXPECTED_PROFILE STREQUAL "n16r8_dram" AND NOT CONFIG_CAMERA_BOARD_N16R8_DRAM)
    message(FATAL_ERROR "n16r8_dram build directory requires the N16R8 / PSRAM OFF board selection")
elseif(CAMERA_EXPECTED_PROFILE STREQUAL "n16r2_psram" AND NOT CONFIG_CAMERA_BOARD_N16R2_PSRAM)
    message(FATAL_ERROR "n16r2_psram build directory requires the N16R2 / Quad PSRAM board selection")
endif()

idf_component_register(
    SRCS "app_main.c" "board.c" "camera_service.c" "display.c"
         "jpeg_preview.c" "sd_card.c" "photo_store.c" "photo_gallery.c"
         "ui_model.c" "ui_render.c" "ui_pixels.c" "ui_display.c"
         "settings_store.c" "web_service.c" "photo_access.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp32-camera esp_driver_gpio esp_driver_spi esp_driver_sdmmc
                  esp_lcd esp_psram esp_timer esp_rom fatfs sdmmc nvs_flash
                  esp_wifi esp_netif esp_event esp_http_server json esp_driver_ledc
    EMBED_FILES "web/index.html" "web/style.css" "web/app.js"
)
