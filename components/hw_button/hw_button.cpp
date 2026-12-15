#include "hw_button.h"

namespace Hardware {

    esp_err_t Button::init() {
        gpio_config_t cfg = {};
        cfg.pin_bit_mask = 1ULL << _pin;
        cfg.mode = GPIO_MODE_INPUT;
        cfg.pull_up_en = (_active_level == 0) ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
        cfg.pull_down_en = (_active_level == 1) ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
        cfg.intr_type = GPIO_INTR_DISABLE;

        const esp_err_t err = gpio_config(&cfg);
        if (err != ESP_OK) return err;

        sync_initial_state();
        return ESP_OK;
    }

    void Button::sync_initial_state() noexcept {
        _raw_down = _stable_down = (gpio_get_level(_pin) == _active_level);
        _long_fired = false;
        _t_edge = _t_press = xTaskGetTickCount();
    }

    Button::Event Button::update() noexcept {
        const TickType_t now = xTaskGetTickCount();
        const bool raw_down = (gpio_get_level(_pin) == _active_level);

        if (raw_down != _raw_down) {  // the level moved: restart the settle timer
            _raw_down = raw_down;
            _t_edge = now;
            return Event::NONE;
        }

        // The level has been unchanged since _t_edge. Unsigned subtraction is wrap-safe across the
        // tick counter overflow.
        if (_raw_down != _stable_down && static_cast<TickType_t>(now - _t_edge) >= kDebounce) {
            _stable_down = _raw_down;
            if (_stable_down) {
                _t_press = now;
                _long_fired = false;
                return Event::PRESSED;
            }
            return Event::RELEASED;
        }

        if (_stable_down && !_long_fired && static_cast<TickType_t>(now - _t_press) >= kLongPress) {
            _long_fired = true;
            return Event::LONG_PRESS;
        }
        return Event::NONE;
    }
}  // namespace Hardware