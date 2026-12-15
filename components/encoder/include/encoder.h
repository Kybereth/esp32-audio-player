#pragma once
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "lvgl.h"
#include <cstdint>
#include <functional>
#include <utility>

namespace Hardware {
    class Encoder {
    public:
        // Decides whether encoder movement is forwarded to the UI:
        //   true  -> deliver it
        //   false -> swallow it (e.g. the first turn only wakes the sleeping screen).
        // The encoder knows nothing about displays: the owner injects this callable.
        // It runs inside the LVGL task, so it must be short and must not take the LVGL lock.
        using InputGate = std::function<bool()>;

        Encoder(gpio_num_t pin_a, gpio_num_t pin_b);
        ~Encoder();
        Encoder(const Encoder&) = delete;
        Encoder& operator=(const Encoder&) = delete;

        // Call BEFORE init(): std::function must not be reassigned while LVGL is polling.
        void set_input_gate(InputGate gate) { _gate = std::move(gate); }

        void init();
        void attach_to_group(lv_group_t* group) {
            if (_indev_handle && group) {
                lv_indev_set_group(_indev_handle, group);
            }
        }

        // Detents since the previous call (consumes them). Call from ONE context: the LVGL task.
        int32_t get_diff();

    private:
        static void lvgl_read_cb(lv_indev_t* indev, lv_indev_data_t* data);

        static constexpr int32_t kCountsPerDetent = 2;
        static constexpr int kPcntLimit = 32000;   // hardware counter range
        static constexpr int kRecentreAt = 16000;  // re-zero the counter long before it can reach the limit

        gpio_num_t _pin_a;
        gpio_num_t _pin_b;
        lv_indev_t* _indev_handle{nullptr};
        InputGate _gate;

        pcnt_unit_handle_t _pcnt_unit{nullptr};
        pcnt_channel_handle_t _pcnt_chan_a{nullptr};
        pcnt_channel_handle_t _pcnt_chan_b{nullptr};

        int32_t _pulse_accumulator{0};  // raw quadrature counts not yet converted to whole detents
        int _last_raw{0};               // counter value at the previous read
    };

}  // namespace Hardware