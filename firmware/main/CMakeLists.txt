idf_component_register(
    SRCS "main.c"
         "board/board_i2c.c"
         "board/board_display.c"
         "board/board_touch.c"
         "board/board_audio.c"
         "board/board_imu.c"
         "board/board_buttons.c"
         "board/board_battery.c"
         "ui/ui_lvgl.c"
         "ui/ui_face.c"
         "ui/ui_demo.c"
         "ui/ui_toast.c"
         "ui/ui_menu.c"
         "ui/ui_stats.c"
         "input/gesture.c"
         "input/input_touch.c"
         "pet/pet.c"
         "app/pet_service.c"
         "hw_test/hw_test.c"
         "power/power_screen.c"
    INCLUDE_DIRS "." "board" "ui" "pet" "hw_test" "power" "app" "input"
    PRIV_REQUIRES esp_driver_i2c esp_driver_gpio esp_driver_spi esp_driver_ledc esp_driver_i2s
                  esp_lcd esp_adc esp_timer nvs_flash
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
