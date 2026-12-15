#pragma once
#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdint>

namespace Hardware {

    // Debounced push button as a purely NON-BLOCKING state machine (no vTaskDelay anywhere).
    //
    // Call update() periodically (<= 10 ms) from ONE task; it returns at most one event per call.
    //  * both edges are debounced: a level change is accepted only after it has been stable for
    //    kDebounce
    //  * LONG_PRESS fires once while the button is still held
    //  * time is measured with xTaskGetTickCount() using unsigned subtraction (wrap-safe)
    //
    // FreeRTOS tick granularity is 1000/CONFIG_FREERTOS_HZ ms (10 ms by default), so the 30 ms
    // debounce is 3 ticks: poll at <= 10 ms.
    class Button {
    public:
        enum class Event : uint8_t { NONE, PRESSED, RELEASED, LONG_PRESS };

        explicit Button(gpio_num_t pin, bool active_low = true) noexcept
            : _pin(pin), _active_level(active_low ? 0 : 1) {}

        // Configures the pin and latches the current level, so a button that is held while
        // the device boots does not produce a phantom press.
        esp_err_t init();

        // Non-blocking. Never delays, never allocates.
        Event update() noexcept;

        // Debounced level
        bool is_down() const noexcept { return _stable_down; }

    private:
        static constexpr TickType_t kDebounce = pdMS_TO_TICKS(30);
        static constexpr TickType_t kLongPress = pdMS_TO_TICKS(800);

        void sync_initial_state() noexcept;

        const gpio_num_t _pin;
        const int _active_level;   // GPIO level that means "pressed"
        bool _raw_down{false};     // last sampled level
        bool _stable_down{false};  // debounced level
        bool _long_fired{false};
        TickType_t _t_edge{0};   // tick of the last raw level change
        TickType_t _t_press{0};  // tick at which the debounced press was accepted
    };
}  // namespace Hardware