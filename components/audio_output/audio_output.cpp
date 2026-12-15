#include "audio_output.h"
#include "app_config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "i_audio_decoder.h"
#include <cmath>

namespace Hardware {
    void AudioOutput::init() {
        i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
        chan_cfg.dma_desc_num = 8;
        chan_cfg.dma_frame_num = 1023;
        chan_cfg.auto_clear = true;

        i2s_new_channel(&chan_cfg, &_tx_handle, NULL);

        i2s_std_config_t std_cfg = {
            .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(44100),
            .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
            .gpio_cfg =
                {
                    .mclk = I2S_GPIO_UNUSED,
                    .bclk = (gpio_num_t)PIN_NUM_I2S_BCK,
                    .ws = (gpio_num_t)PIN_NUM_I2S_LRCK,
                    .dout = (gpio_num_t)PIN_NUM_I2S_DIN,
                    .din = I2S_GPIO_UNUSED,
                    .invert_flags =
                        {
                            .mclk_inv = false,
                            .bclk_inv = false,
                            .ws_inv = false,
                        },
                },
        };
        // std_cfg.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;

        i2s_channel_init_std_mode(_tx_handle, &std_cfg);
        i2s_channel_enable(_tx_handle);
    };

    bool AudioOutput::play(Audio::IAudioDecoder* decoder) {
        if (decoder == nullptr) {
            return false;
        }
        i2s_channel_disable(_tx_handle);

        i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(decoder->get_sample_rate());
        i2s_channel_reconfig_std_clock(_tx_handle, &clk_cfg);

        i2s_channel_enable(_tx_handle);

        const size_t CHUNK_SIZE = 4096;

        int16_t pcm_buffer[CHUNK_SIZE];
        /*
        if (pcm_buffer == nullptr) {
            ESP_LOGI("AUDIO", "Not enough memory for PCM buffer!");
            return false;
        }*/
        ESP_LOGI("AUDIO", "Playing audio at %lu Hz", decoder->get_sample_rate());

        float volume = 0.3f;
        while (!decoder->is_eof()) {
            size_t samples = decoder->decode(pcm_buffer, CHUNK_SIZE);

            if (samples > 0) {
                for (size_t i = 0; i < samples; i++) {
                    pcm_buffer[i] = (int16_t)(pcm_buffer[i] * volume);
                }

                size_t bytes_written = 0;
                i2s_channel_write(_tx_handle, pcm_buffer, samples * sizeof(int16_t), &bytes_written, portMAX_DELAY);
            }
        }

        ESP_LOGI("AUDIO", "Track finished");
        return true;
    }

    void AudioOutput::pause() { i2s_channel_disable(_tx_handle); };

    void AudioOutput::resume() { i2s_channel_enable(_tx_handle); };

    void AudioOutput::reconfigure(uint32_t sample_rate) {
        i2s_channel_disable(_tx_handle);
        i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate);
        i2s_channel_reconfig_std_clock(_tx_handle, &clk_cfg);
        i2s_channel_enable(_tx_handle);
    };

    void AudioOutput::test() {
        const int SAMPLE_RATE = 44100;
        const int FREQ = 440.0f;
        const int AMPL = 10000;

        const int CHUNK_SIZE = 1024;

        int16_t* buff = new int16_t[CHUNK_SIZE * 2];
        if (buff == nullptr) {
            ESP_LOGI("AUDIO_TEST", "CAN'T ALOCATE MEMORY");
            return;
        }

        float phase = 0.0f;
        float phase_increment = (2.0f * (float)M_PI * FREQ) / SAMPLE_RATE;

        ESP_LOGI("AUDIO_TEST", "Start audio generator");
        for (int chunk = 0; chunk < 215; chunk++) {
            for (int i = 0; i < CHUNK_SIZE; i++) {
                int16_t sample = (int16_t)(AMPL * sinf(phase));

                buff[i * 2] = sample;
                buff[i * 2 + 1] = sample;

                phase += phase_increment;
                if (phase >= 2.0f * (float)M_PI) {
                    phase -= 2.0f * (float)M_PI;
                }
            }
            size_t bytes_written = 0;

            i2s_channel_write(_tx_handle, buff, CHUNK_SIZE * 2 * sizeof(int16_t), &bytes_written, portMAX_DELAY);
        }
        delete[] buff;
        ESP_LOGI("AUDIO_TEST", "SOUND IS SUCCESFULL");
    };

    size_t AudioOutput::write(int16_t* buffer, size_t size) {
        size_t bytes_written = 0;
        i2s_channel_write(_tx_handle, buffer, size, &bytes_written, portMAX_DELAY);
        return bytes_written;
    };

    void AudioOutput::flush() {
        if (_tx_handle == nullptr) return;

        int16_t silence[512] = {0};
        size_t bytes_writtn = 0;

        for (int i = 0; i < 32; i++) {
            i2s_channel_write(_tx_handle, silence, sizeof(silence), &bytes_writtn, portMAX_DELAY);
        }
    }

}  // namespace Hardware
