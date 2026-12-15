#include "input_manager.h"
#include "esp_log.h"
#include <cassert>

namespace Hardware {

    static const char* const TAG = "INPUT";

    InputManager::InputManager(ActivityGate& gate, Sink sink) : _gate(gate), _sink(std::move(sink)) {}

    InputManager::~InputManager() { stop(); }

    esp_err_t InputManager::add_button(InputId id, Button& button) {
        if (_running.load()) return ESP_ERR_INVALID_STATE;
        if (_count >= kMaxButtons) return ESP_ERR_NO_MEM;
        _slots[_count].id = id;
        _slots[_count].button = &button;
        _slots[_count].swallow = false;
        ++_count;
        return ESP_OK;
    }

    void InputManager::poll_once() {
        for (size_t i = 0; i < _count; ++i) {
            Slot& s = _slots[i];
            const Button::Event e = s.button->update();
            if (e == Button::Event::NONE) continue;

            if (e == Button::Event::PRESSED) {
                s.swallow = !_gate.on_input();
                if (s.swallow) continue;
            } else {
                _gate.on_input();
                if (s.swallow) {
                    if (e == Button::Event::RELEASED) s.swallow = false;
                    continue;
                }
            }

            if (_sink) _sink(InputEvent{s.id, e});
        }

        for (size_t i = 0; i < _count; ++i) {
            if (_slots[i].button->is_down()) _gate.touch();
        }
        _gate.poll();
    }

    esp_err_t InputManager::start(uint32_t period_ms) {
        if (_running.exchange(true)) return ESP_OK;

        _period_ticks = pdMS_TO_TICKS(period_ms);
        if (_period_ticks == 0) _period_ticks = 1;
        _quit.store(false);
        _joiner = nullptr;
        _gate.touch();

        if (xTaskCreate(&InputManager::task_entry, "input_task", 4096, this, 4, nullptr) != pdPASS) {
            _running.store(false);
            ESP_LOGE(TAG, "Could not create the input task");
            return ESP_ERR_NO_MEM;
        }
        return ESP_OK;
    }

    void InputManager::stop() {
        if (!_running.load()) return;
        _joiner = xTaskGetCurrentTaskHandle();  // publish BEFORE signalling
        _quit.store(true);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
        _joiner = nullptr;
    }

    void InputManager::task_entry(void* self) {
        static_cast<InputManager*>(self)->run();
        vTaskDelete(nullptr);
    }

    void InputManager::run() {
        TickType_t wake = xTaskGetTickCount();
        while (!_quit.load()) {
            poll_once();
            xTaskDelayUntil(&wake, _period_ticks);  // fixed cadence, no drift
        }
        _running.store(false);
        if (TaskHandle_t joiner = _joiner) xTaskNotifyGive(joiner);
    }
}  // namespace Hardware
