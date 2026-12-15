#pragma once
#include "activity_gate.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_button.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace Hardware {

    enum class InputId : uint8_t { SELECT, PLAY_PAUSE, BACK };

    struct InputEvent {
        InputId id;
        Button::Event kind;  // PRESSED / RELEASED / LONG_PRESS
    };

    // Polls the buttons from its own task at a fixed cadence (xTaskDelayUntil: no drift, no
    // blocking debounce) and forwards events through an injected sink. It depends on neither
    // the display nor the player: main.cpp wires them together.
    //
    // Screen wake-up: every event is first offered to the ActivityGate. If it only woke the
    // screen, it is swallowed - together with the rest of that press (its LONG_PRESS and its
    // RELEASED), so the UI never sees half a gesture. A button that is being held counts as
    // activity, so the screen cannot go dark in the middle of a gesture.
    class InputManager {
    public:
        using Sink = std::function<void(const InputEvent&)>;
        static constexpr size_t kMaxButtons = 8;

        InputManager(ActivityGate& gate, Sink sink);
        ~InputManager();
        InputManager(const InputManager&) = delete;
        InputManager& operator=(const InputManager&) = delete;

        // Register before start(). The Button must outlive the manager.
        esp_err_t add_button(InputId id, Button& button);

        // Starts the polling task. Idempotent.
        esp_err_t start(uint32_t period_ms = 10);
        // Stops and joins the task. Never call it from the sink.
        void stop();

        // One polling pass over all buttons (+ the gate's idle check). The task calls this;
        // it is public so it can be driven deterministically from tests.
        void poll_once();

    private:
        struct Slot {
            InputId id{InputId::SELECT};
            Button* button{nullptr};
            bool swallow{false};  // this press only woke the screen
        };

        static void task_entry(void* self);
        void run();

        ActivityGate& _gate;
        Sink _sink;
        Slot _slots[kMaxButtons];
        size_t _count{0};
        TickType_t _period_ticks{1};

        std::atomic<bool> _running{false};
        std::atomic<bool> _quit{false};
        TaskHandle_t _joiner{nullptr};
    };
}  // namespace Hardware
