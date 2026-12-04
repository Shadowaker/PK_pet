idf_component_register(
    SRCS "main.c"
         "board/board_i2c.c"
    INCLUDE_DIRS "." "board"
    PRIV_REQUIRES esp_driver_i2c esp_driver_gpio esp_driver_spi
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
