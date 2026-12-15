#include "app_config.h"
#include "display.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"

static const char* TAG = "DisplayLVGL";

namespace Hardware {
    void Display::init_lvgl_port() {
        lvgl_port_cfg_t lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
        lvgl_port_cfg.task_priority = 5;
        lvgl_port_cfg.task_stack = 8192;
        lvgl_port_cfg.task_affinity = 0;

        ESP_ERROR_CHECK(lvgl_port_init(&lvgl_port_cfg));

        lvgl_port_display_cfg_t disp_cfg = {};
        disp_cfg.io_handle = _io_handle;
        disp_cfg.panel_handle = _panel_handle;
        disp_cfg.buffer_size = LCD_H_RES * 40;
        disp_cfg.double_buffer = false;
        disp_cfg.hres = LCD_H_RES;
        disp_cfg.vres = LCD_V_RES;
        disp_cfg.monochrome = false;
        disp_cfg.flags.buff_dma = false;
        disp_cfg.flags.swap_bytes = true;

        lv_display_t* disp_handle;
        disp_handle = lvgl_port_add_disp(&disp_cfg);
        if (disp_handle == nullptr) {
            ESP_LOGE(TAG, "Display initizalization error in LVGL!");
            return;
        }

        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(_panel_handle, false));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(_panel_handle, false, true));
    }

}  // namespace Hardware