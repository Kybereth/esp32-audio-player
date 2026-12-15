#pragma once
#include "esp_lcd_types.h"
#include "esp_lvgl_port.h"
#include "lvgl.h"

namespace Hardware {
    class Display {
    public:
        Display() = default;

        Display(const Display&) = delete;
        Display& operator=(const Display&) = delete;

        void init();

        void clear(uint16_t color);

        bool lock(int32_t timeout_ms) { return lvgl_port_lock(timeout_ms); }
        void unlock() { lvgl_port_unlock(); }

        // Backlight on/off. A single GPIO write: safe to call from any task, never blocks.
        void set_backlight(bool on);

    private:
        void init_spi_bus();
        void init_lcd_panel();
        void init_lvgl_port();

        esp_lcd_panel_handle_t _panel_handle{nullptr};
        esp_lcd_panel_io_handle_t _io_handle{nullptr};

        bool _is_initialized{false};
    };

}  // namespace Hardware
