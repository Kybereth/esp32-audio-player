idf_component_register(
    SRCS 
        "src/display_core.cpp"
        "src/display_lvgl.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_lcd lvgl espressif__esp_lvgl_port espressif__esp_lcd_gc9a01 esp_driver_gpio esp_driver_spi global_config
)