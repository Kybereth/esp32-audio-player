#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <utility>

namespace Hardware {

    // Idle / wake policy for the screen. It knows nothing about Display, LVGL or GPIO: the owner
    // injects what "sleep" and "wake" mean, so input drivers never need an extern reference to
    // the display.
    //
    // Every input source (encoder, buttons, ...) reports activity through on_input():
    //   returns true  -> deliver the event to the UI
    //   returns false -> the screen was asleep: the event was consumed because it only woke it
    //
    // Thread-safe and non-blocking; the hooks are invoked from the calling task, so they must be
    // short and must not take the LVGL lock (the encoder calls from inside the LVGL task).
    class ActivityGate {
    public:
        struct Hooks {
            std::function<void()> on_sleep;
            std::function<void()> on_wake;
        };

        ActivityGate(Hooks hooks, uint32_t idle_ms) : _hooks(std::move(hooks)), _idle_ticks(pdMS_TO_TICKS(idle_ms)) {}

        ActivityGate(const ActivityGate&) = delete;
        ActivityGate& operator=(const ActivityGate&) = delete;

        ActivityGate(const ActivityGate&&) = delete;
        ActivityGate& operator=(const ActivityGate&&) = delete;

        // Marks "now" as the latest activity, without wake/swallow semantics. The idle timer
        // must start when polling starts (InputManager::start() calls this), not at tick 0:
        // otherwise the first poll() would see an ancient last-activity time and put the
        // screen to sleep immediately whenever boot took longer than the idle timeout.
        void touch() { _last.store(xTaskGetTickCount(), std::memory_order_relaxed); }

        bool on_input() {
            touch();
            if (_awake.exchange(true, std::memory_order_acq_rel)) return true;  // already awake
            if (_hooks.on_wake) _hooks.on_wake();
            return false;
        }

        // Cheap and non-blocking;
        void poll() {
            if (!_awake.load(std::memory_order_acquire)) return;
            const TickType_t idle =
                static_cast<TickType_t>(xTaskGetTickCount() - _last.load(std::memory_order_relaxed));
            if (idle >= _idle_ticks && _awake.exchange(false, std::memory_order_acq_rel)) {
                if (_hooks.on_sleep) _hooks.on_sleep();
            }
        }

        bool is_awake() const { return _awake.load(std::memory_order_acquire); }

    private:
        Hooks _hooks;
        const TickType_t _idle_ticks;
        std::atomic<TickType_t> _last{0};
        std::atomic<bool> _awake{true};
    };
}  // namespace Hardware
