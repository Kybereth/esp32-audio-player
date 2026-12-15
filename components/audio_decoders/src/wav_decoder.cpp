#include "wav_decoder.h"
#include "esp_log.h"

namespace Audio {
    struct __attribute__((packed)) WavHeader {
        char chunkTag[4];
        uint32_t fileSize;
        char typeHeader[4];
        char fmt[4];
        uint32_t fmtSize;
        uint16_t audioFormat;
        uint16_t channels;
        uint32_t sampleRate;
        uint32_t byteRate;
        uint16_t blockAlign;
        uint16_t bitPerSample;
    };

    void WavDecoder::_close() {
        if (_file != nullptr) {
            fclose(_file);
            _file = nullptr;
        }
        _is_eof = true;
    }

    bool WavDecoder::open(const char* file_path) {
        _decoded_samples = 0;

        _file = fopen(file_path, "rb");

        if (_file == nullptr) {
            ESP_LOGI("WAV", "Can't open file: %s", file_path);
            return false;
        }

        WavHeader header;

        if (!fread(&header, sizeof(WavHeader), 1, _file)) {
            _close();
            return false;
        }

        if (header.audioFormat != 1) {
            ESP_LOGI("WAV", "Only uncompressed PCM (format 1) is supported!");
            _close();
            return false;
        }
        if (memcmp(header.chunkTag, "RIFF", 4) != 0 || memcmp(header.typeHeader, "WAVE", 4) != 0 ||
            memcmp(header.fmt, "fmt ", 4) != 0) {
            ESP_LOGI("WAV", "Not a valid WAV format!");
            _close();
            return false;
        }

        _channels = header.channels;
        _sample_rate = header.sampleRate;

        if (header.fmtSize > 16) {
            fseek(_file, header.fmtSize - 16, SEEK_CUR);
        }

        char chunkId[4];
        uint32_t chunkSize;

        while (fread(chunkId, 1, 4, _file) == 4 && fread(&chunkSize, 4, 1, _file) == 1) {
            if (memcmp(chunkId, "data", 4) == 0) {
                _is_eof = false;
                _blockAlign = header.blockAlign;
                _data_offset = ftell(_file);

                ESP_LOGI("WAV", "Ready! SampleRate: %lu, Channels: %d", _sample_rate, _channels);

                if (header.byteRate > 0) {
                    _total_sec = chunkSize / header.byteRate;
                } else {
                    _total_sec = 0;
                }
                return true;
            }

            fseek(_file, chunkSize, SEEK_CUR);
        }

        ESP_LOGI("WAV", "Could not find 'data' chunk.");
        _close();
        return false;
    }

    size_t WavDecoder::decode(int16_t* pcm_buffer, size_t max_samples) {
        if (_is_eof) return 0;
        if (_channels == 2) {
            size_t read_samples = fread(pcm_buffer, sizeof(int16_t), max_samples, _file);
            if (read_samples == 0) {
                _is_eof = true;
            }
            _decoded_samples += read_samples;
            return read_samples;
        } else {
            size_t to_read = max_samples / 2;
            size_t read_samples = fread(pcm_buffer, sizeof(int16_t), to_read, _file);

            if (read_samples == 0) {
                _is_eof = true;
                return 0;
            }

            for (int i = read_samples - 1; i >= 0; i--) {
                pcm_buffer[i * 2] = pcm_buffer[i];
                pcm_buffer[i * 2 + 1] = pcm_buffer[i];
            }
            _decoded_samples += read_samples * 2;
            return read_samples * 2;
        }
    }

    bool WavDecoder::seek(size_t seek_sec) {
        if (_file == nullptr || _total_sec == 0 || seek_sec > _total_sec) {
            return false;
        }

        size_t target_byte = _data_offset + _sample_rate * _blockAlign * seek_sec;
        if (fseek(_file, target_byte, SEEK_SET) != 0) {
            return false;
        }

        _decoded_samples = _sample_rate * seek_sec * _channels;
        _is_eof = false;
        return true;
    }
}  // namespace Audio