#include "ogg_decoder.h"
#include "esp_log.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace Audio {

    void OggDecoder::_close() {
        if (_vorbis != nullptr) {
            stb_vorbis_close(_vorbis);
            _vorbis = nullptr;
        }
        _is_eof = true;
    }

    bool OggDecoder::open(const char* file_path) {
        _decoded_samples = 0;
        _close();

        int error = 0;

        _vorbis = stb_vorbis_open_filename(file_path, &error, nullptr);

        if (_vorbis == nullptr) {
            ESP_LOGI("OGG", "Can't open file: %s. Error code: %d", file_path, error);
            return false;
        }

        stb_vorbis_info info = stb_vorbis_get_info(_vorbis);

        _channels = info.channels;
        _sample_rate = info.sample_rate;
        _total_sec = stb_vorbis_stream_length_in_seconds(_vorbis);
        _is_eof = false;

        ESP_LOGI("OGG", "Ready! SampleRate: %lu, Channels: %d", _sample_rate, _channels);
        return true;
    }

    size_t OggDecoder::decode(int16_t* pcm_buffer, size_t max_samples) {
        if (_is_eof || _vorbis == nullptr) return 0;

        int samples_per_channel = stb_vorbis_get_samples_short_interleaved(_vorbis, _channels, pcm_buffer, max_samples);

        if (samples_per_channel == 0) {
            _is_eof = true;
            return 0;
        }
        _decoded_samples += samples_per_channel * _channels;

        return samples_per_channel * _channels;
    }

    bool OggDecoder::seek(size_t seek_sec) {
        if (_vorbis == nullptr || _total_sec == 0 || seek_sec > _total_sec) {
            return false;
        }

        unsigned int target_sample = (unsigned int)(seek_sec * _sample_rate);

        if (stb_vorbis_seek(_vorbis, target_sample) == 0) {
            return false;
        }

        _is_eof = false;
        _decoded_samples = (uint64_t)seek_sec * _sample_rate * _channels;

        return true;
    }
}  // namespace Audio