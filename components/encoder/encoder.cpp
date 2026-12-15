#include "encoder.h"
#include "esp_err.h"

namespace Hardware {
    Encoder::Encoder(gpio_num_t pin_a, gpio_num_t pin_b) : _pin_a(pin_a), _pin_b(pin_b) {}

    Encoder::~Encoder() {
        // Only the PCNT resources are released here. The lv_indev belongs to LVGL (deleting it
        // needs the LVGL lock, and an Encoder is a program-lifetime object in practice).
        if (_pcnt_unit != nullptr) {
            pcnt_unit_stop(_pcnt_unit);
            pcnt_unit_disable(_pcnt_unit);
            if (_pcnt_chan_a) pcnt_del_channel(_pcnt_chan_a);
            if (_pcnt_chan_b) pcnt_del_channel(_pcnt_chan_b);
            pcnt_del_unit(_pcnt_unit);
        }
    }

    int32_t Encoder::get_diff() {
        if (_pcnt_unit == nullptr) return 0;

        int raw = 0;
        if (pcnt_unit_get_count(_pcnt_unit, &raw) != ESP_OK) return 0;

        _pulse_accumulator += raw - _last_raw;
        _last_raw = raw;

        if (raw > kRecentreAt || raw < -kRecentreAt) {  // rare (every ~8000 detents in one direction)
            if (pcnt_unit_clear_count(_pcnt_unit) == ESP_OK) {
                _last_raw = 0;
            }
        }

        const int32_t steps = _pulse_accumulator / kCountsPerDetent;
        _pulse_accumulator -= steps * kCountsPerDetent;
        return steps;
    }

    void Encoder::lvgl_read_cb(lv_indev_t* indev, lv_indev_data_t* data) {
        data->state = LV_INDEV_STATE_RELEASED;
        data->enc_diff = 0;

        Encoder* instance = (Encoder*)lv_indev_get_user_data(indev);
        if (instance == nullptr) return;

        // Always consume the hardware counts, even when the movement is swallowed below:
        // otherwise the turn that woke the screen would be replayed on the next poll.
        const int32_t steps = instance->get_diff();
        if (steps == 0) return;

        if (instance->_gate && !instance->_gate()) {
            return;  // first turn on a dark screen: it only wakes it
        }
        data->enc_diff = static_cast<int16_t>(steps);
    }

    void Encoder::init() {
        gpio_pullup_en(_pin_a);
        gpio_pullup_en(_pin_b);

        pcnt_unit_config_t pcnt_un_cfg = {};
        pcnt_un_cfg.high_limit = kPcntLimit;
        pcnt_un_cfg.low_limit = -kPcntLimit;
        pcnt_un_cfg.flags.accum_count = false;

        ESP_ERROR_CHECK(pcnt_new_unit(&pcnt_un_cfg, &_pcnt_unit));

        pcnt_chan_config_t pcnt_chan_a_cfg = {};
        pcnt_chan_a_cfg.edge_gpio_num = _pin_a;
        pcnt_chan_a_cfg.level_gpio_num = _pin_b;

        pcnt_chan_config_t pcnt_chan_b_cfg = {};
        pcnt_chan_b_cfg.edge_gpio_num = _pin_b;
        pcnt_chan_b_cfg.level_gpio_num = _pin_a;

        ESP_ERROR_CHECK(pcnt_new_channel(_pcnt_unit, &pcnt_chan_a_cfg, &_pcnt_chan_a));
        ESP_ERROR_CHECK(pcnt_new_channel(_pcnt_unit, &pcnt_chan_b_cfg, &_pcnt_chan_b));

        ESP_ERROR_CHECK(pcnt_channel_set_edge_action(_pcnt_chan_a, PCNT_CHANNEL_EDGE_ACTION_DECREASE,
                                                     PCNT_CHANNEL_EDGE_ACTION_INCREASE));
        ESP_ERROR_CHECK(pcnt_channel_set_edge_action(_pcnt_chan_b, PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                                     PCNT_CHANNEL_EDGE_ACTION_DECREASE));

        ESP_ERROR_CHECK(pcnt_channel_set_level_action(_pcnt_chan_a, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                                      PCNT_CHANNEL_LEVEL_ACTION_INVERSE));
        ESP_ERROR_CHECK(pcnt_channel_set_level_action(_pcnt_chan_b, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                                      PCNT_CHANNEL_LEVEL_ACTION_INVERSE));

        pcnt_glitch_filter_config_t filter_config = {};
        filter_config.max_glitch_ns = 1000;

        ESP_ERROR_CHECK(pcnt_unit_set_glitch_filter(_pcnt_unit, &filter_config));

        ESP_ERROR_CHECK(pcnt_unit_enable(_pcnt_unit));
        ESP_ERROR_CHECK(pcnt_unit_start(_pcnt_unit));

        _indev_handle = lv_indev_create();
        lv_indev_set_type(_indev_handle, LV_INDEV_TYPE_ENCODER);
        lv_indev_set_read_cb(_indev_handle, Encoder::lvgl_read_cb);
        lv_indev_set_user_data(_indev_handle, this);
    }

}  // namespace Hardware