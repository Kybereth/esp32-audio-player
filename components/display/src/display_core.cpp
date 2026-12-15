#include "app_config.h"
#include "display.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_gc9a01.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"

static const char* TAG = "DisplayCore";

namespace Hardware {

    void Display::init() {
        if (_is_initialized) return;

        gpio_config_t bk_gpio_conf = {};
        bk_gpio_conf.pin_bit_mask = (1UL << PIN_NUM_LCD_BCKL);
        bk_gpio_conf.mode = GPIO_MODE_OUTPUT;

        ESP_ERROR_CHECK(gpio_config(&bk_gpio_conf));

        init_spi_bus();
        init_lcd_panel();
        init_lvgl_port();

        set_backlight(true);

        _is_initialized = true;
        ESP_LOGI(TAG, "Display succussfuly initizalizated!");
    }

    void Display::set_backlight(bool on) { gpio_set_level((gpio_num_t)PIN_NUM_LCD_BCKL, on ? 1 : 0); }

    void Display::init_spi_bus() {
        spi_bus_config_t spi_bus_cfg = {
            .mosi_io_num = PIN_NUM_LCD_MOSI,
            .miso_io_num = PIN_NUM_LCD_MISO,
            .sclk_io_num = PIN_NUM_LCD_CLK,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = LCD_H_RES * 80 * sizeof(uint16_t),
        };
        ESP_ERROR_CHECK(spi_bus_initialize(LCD_HOST, &spi_bus_cfg, SPI_DMA_CH_AUTO));
    }

    void Display::init_lcd_panel() {
        gpio_reset_pin((gpio_num_t)PIN_NUM_LCD_DC);

        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.dc_gpio_num = PIN_NUM_LCD_DC;
        io_config.cs_gpio_num = PIN_NUM_LCD_CS;
        io_config.pclk_hz = 10 * 1000 * 1000;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        io_config.spi_mode = 0;
        io_config.trans_queue_depth = 10;

        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &_io_handle));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = PIN_NUM_LCD_RST;
        panel_config.rgb_endian = LCD_RGB_ELEMENT_ORDER_BGR;
        panel_config.bits_per_pixel = 16;

        ESP_ERROR_CHECK(esp_lcd_new_panel_gc9a01(_io_handle, &panel_config, &_panel_handle));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(_panel_handle));
        ESP_ERROR_CHECK(esp_lcd_panel_init(_panel_handle));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(_panel_handle, true));

        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(_panel_handle, true));
    }

    void Display::clear(uint16_t color) {
        uint16_t buffer[LCD_H_RES];

        for (int x = 0; x < LCD_H_RES; x++) {
            buffer[x] = color;
        }

        for (int y = 0; y < LCD_V_RES; y++) {
            esp_lcd_panel_draw_bitmap(_panel_handle, 0, y, LCD_H_RES, y + 1, buffer);
        }
    }
}  // namespace Hardware
