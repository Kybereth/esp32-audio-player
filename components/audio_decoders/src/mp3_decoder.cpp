#include "mp3_decoder.h"
#include "esp_log.h"
#include <algorithm>
#include <cstring>
#include <new>

namespace Audio {

    static const char* const TAG = "MP3";

    void Mp3Decoder::close() {
        _file.reset();
        _buf.reset();
        _pos = _end = 0;
        _pcm_pos = _pcm_len = 0;
        _src_eof = true;
        _is_eof = true;
    }

    void Mp3Decoder::refill() {
        if (_src_eof || !_file || (_end - _pos) >= kRefillBelow) return;

        if (_pos != 0) {  // compact: move the unread tail to the front (rare, ~once per 10 frames)
            std::memmove(_buf.get(), _buf.get() + _pos, _end - _pos);
            _end -= _pos;
            _pos = 0;
        }

        const size_t n = fread(_buf.get() + _end, 1, kInputBufSize - _end, _file.get());
        _end += n;
        if (n == 0) {  // a short read is fine; only a zero-byte read means "nothing more"
            _src_eof = true;
            if (ferror(_file.get())) ESP_LOGE(TAG, "Read error on the SD card");
        }
    }

    int Mp3Decoder::step(mp3dec_frame_info_t& info) {
        refill();
        if (_pos == _end) return -1;  // window empty and the file is exhausted

        const int samples = mp3dec_decode_frame(&_dec, _buf.get() + _pos, static_cast<int>(_end - _pos), _pcm, &info);

        if (info.frame_bytes > 0) {  // consumed a frame and/or skipped junk
            _pos += static_cast<size_t>(info.frame_bytes);
            return samples > 0 ? samples : 0;
        }

        // frame_bytes == 0: the decoder needs more bytes than the window currently holds.
        if (_src_eof) {  // truncated last frame / trailing tag: that is the true end
            _pos = _end;
            return -1;
        }
        if ((_end - _pos) >= kRefillBelow) {  // reading more cannot help: resync one byte (guarantees progress)
            ++_pos;
            return 0;
        }
        return 0;  // the next step() refills first
    }

    bool Mp3Decoder::open(const char* file_path) {
        close();  // re-open is safe: nothing leaks, nothing is freed twice
        _decoded_samples = 0;
        _total_sec = 0;
        _channels = 0;
        _sample_rate = 0;

        _file.reset(fopen(file_path, "rb"));
        if (!_file) {
            ESP_LOGW(TAG, "Can't open file: %s", file_path);
            return false;
        }

        if (fseek(_file.get(), 0, SEEK_END) != 0) {
            close();
            return false;
        }
        const long file_size = ftell(_file.get());
        if (file_size <= 0 || fseek(_file.get(), 0, SEEK_SET) != 0) {
            ESP_LOGW(TAG, "File is empty!");
            close();
            return false;
        }

        size_t id3_size = 0;
        unsigned char id3_head[10];
        if (fread(id3_head, 1, 10, _file.get()) == 10) {
            if (id3_head[0] == 'I' && id3_head[1] == 'D' && id3_head[2] == '3') {
                id3_size = 10 + (((size_t)id3_head[6] << 21) | ((size_t)id3_head[7] << 14) |
                                 ((size_t)id3_head[8] << 7) | (size_t)id3_head[9]);
            }
        }
        if (fseek(_file.get(), static_cast<long>(id3_size), SEEK_SET) != 0) {
            ESP_LOGW(TAG, "Could not skip the ID3 tag.");
            close();
            return false;
        }
        const size_t fsz = static_cast<size_t>(file_size);
        _audio_size = (fsz > id3_size) ? (fsz - id3_size) : fsz;
        _data_offset = fsz - _audio_size;

        mp3dec_init(&_dec);

        _buf.reset(new (std::nothrow) uint8_t[kInputBufSize]);
        if (!_buf) {
            ESP_LOGE(TAG, "Out of memory for the input buffer");
            close();
            return false;
        }
        _pos = _end = 0;
        _src_eof = false;
        refill();
        if (_end == 0) {
            ESP_LOGW(TAG, "File is empty!");
            close();
            return false;
        }

        const uint8_t* head = _buf.get();
        for (size_t i = 0; i + 16 < _end && i < 128; i++) {
            if (memcmp(&head[i], "Xing", 4) == 0 || memcmp(&head[i], "Info", 4) == 0) {
                uint32_t flags = ((uint32_t)head[i + 4] << 24 | (uint32_t)head[i + 5] << 16 |
                                  (uint32_t)head[i + 6] << 8 | (uint32_t)head[i + 7]);
                if (flags & 0x0001) {
                    uint32_t total_frames = ((uint32_t)head[i + 8] << 24 | (uint32_t)head[i + 9] << 16 |
                                             (uint32_t)head[i + 10] << 8 | (uint32_t)head[i + 11]);

                    uint32_t sr = 44100;
                    static const uint16_t sr_table[4] = {44100, 48000, 32000, 0};
                    if ((head[0] == 0xff) && ((head[1] & 0xFE) == 0xFA)) {
                        uint8_t sr_idx = (head[2] >> 2) & 0x03;
                        if (sr_table[sr_idx] != 0) sr = sr_table[sr_idx];
                    }
                    _total_sec = (uint32_t)(((uint64_t)total_frames * 1152) / sr);
                    ESP_LOGI(TAG, "VBR header found: Frames=%lu, Duration=%lu sec", (unsigned long)total_frames,
                             (unsigned long)_total_sec);
                }
                break;
            }
        }

        mp3dec_frame_info_t info{};
        for (;;) {
            const int samples = step(info);
            if (samples < 0) break;      // no valid frame in the whole file
            if (samples == 0) continue;  // junk skipped / more data requested

            _channels = static_cast<uint16_t>(info.channels);
            _sample_rate = static_cast<uint32_t>(info.hz);

            if (_total_sec == 0 && info.bitrate_kbps > 0) {
                _total_sec = (uint32_t)(((uint64_t)_audio_size * 8) / ((uint64_t)info.bitrate_kbps * 1000));
            }

            // keep the first frame's PCM: it is delivered by the first decode() call
            _pcm_len = static_cast<size_t>(samples) * static_cast<size_t>(info.channels);
            _pcm_pos = 0;
            _is_eof = false;

            ESP_LOGI(TAG, "Ready! SampleRate: %lu, Channels: %d", (unsigned long)_sample_rate, (int)_channels);
            return true;
        }

        ESP_LOGW(TAG, "Could not find valid audio frames.");
        close();
        return false;
    }

    size_t Mp3Decoder::decode(int16_t* pcm_buffer, size_t max_samples) {
        if (!_file || _is_eof) return 0;

        size_t written = 0;
        while (written < max_samples) {
            if (_pcm_pos < _pcm_len) {  // first drain the frame that is already decoded
                const size_t n = std::min(_pcm_len - _pcm_pos, max_samples - written);
                memcpy(pcm_buffer + written, _pcm + _pcm_pos, n * sizeof(int16_t));
                _pcm_pos += n;
                written += n;
                continue;
            }

            mp3dec_frame_info_t info{};
            const int samples = step(info);
            if (samples < 0) {
                _is_eof = true;
                break;
            }
            if (samples > 0) {
                _pcm_len = static_cast<size_t>(samples) * static_cast<size_t>(info.channels);
                _pcm_pos = 0;
            }
        }

        _decoded_samples += written;
        return written;
    }

    bool Mp3Decoder::seek(size_t seek_sec) {
        // _total_sec == 0 = "duration unknown" = not seekable
        if (!_file || !_buf || _total_sec == 0 || seek_sec > _total_sec) {
            return false;
        }

        const uint64_t target_byte = _data_offset + ((uint64_t)seek_sec * _audio_size) / _total_sec;
        if (fseek(_file.get(), static_cast<long>(target_byte), SEEK_SET) != 0) {
            return false;
        }

        _pos = _end = 0;
        _src_eof = false;
        _pcm_pos = _pcm_len = 0;
        _is_eof = false;

        _decoded_samples = (uint64_t)seek_sec * _sample_rate * _channels;

        mp3dec_init(&_dec);
        return true;
    }
}  // namespace Audio