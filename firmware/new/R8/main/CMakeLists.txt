if(NOT CMAKE_BUILD_EARLY_EXPANSION AND NOT CONFIG_CAMERA_BOARD_N16R8_PSRAM)
    message(FATAL_ERROR "This project is fixed to the N16R8 / Octal PSRAM module")
endif()

if(CONFIG_CAMERA_KEY_TEST_ONLY)
    idf_component_register(
        SRCS "key_test_main.c" "key_test_model.c" "key_test_render.c"
             "display.c" "display_st7735.c" "ui_model.c" "ui_pixels.c"
             "ui_render.c" "ui_render_small.c"
        INCLUDE_DIRS "."
        PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_lcd esp_psram esp_timer
    )
    return()
endif()

idf_component_register(
    SRCS "app_main.c" "board.c" "camera_service.c" "camera_sccb.c" "display.c" "display_st7735.c"
         "jpeg_preview.c" "jpeg_fixed_preview.c" "sd_card.c" "photo_store.c" "photo_gallery.c"
         "photo_thumbnail.c" "photo_thumb_cache.c" "storage_worker.c"
         "ui_model.c" "ui_render.c" "ui_render_small.c" "ui_pixels.c" "ui_display.c"
         "settings_store.c" "web_service.c" "photo_access.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp32-camera esp_driver_gpio esp_driver_spi esp_driver_sdmmc
                  esp_lcd esp_psram esp_timer esp_rom fatfs sdmmc nvs_flash
                  esp_wifi esp_netif esp_event esp_http_server json esp_driver_ledc esp_driver_i2c esp_jpeg
    EMBED_FILES "web/index.html" "web/style.css" "web/app.js"
)
