#pragma once
#include <atomic>
#include <cstdint>

namespace Audio {
    // Decoder contract.
    //
    // THREADING RULE: an instance is owned by exactly one task (the playback engine
    // task). No other task may call into it or keep a pointer to it; other tasks get
    // position/duration through the engine's PlayerStatus snapshot instead.
    class IAudioDecoder {
    public:
        IAudioDecoder() = default;
        virtual ~IAudioDecoder() = default;

        // Derived classes own file handles and buffers: copying would double-own them.
        IAudioDecoder(const IAudioDecoder&) = delete;
        IAudioDecoder& operator=(const IAudioDecoder&) = delete;

        virtual bool open(const char* file_path) = 0;
        virtual size_t decode(int16_t* pcm_buffer, size_t max_samples) = 0;
        virtual bool seek(size_t seek_sec) = 0;

        uint32_t get_total_sec() const { return _total_sec; };
        uint32_t get_sample_rate() const { return _sample_rate; }
        /// true only when no further samples can be produced.
        bool is_eof() const { return _is_eof; };
        uint16_t get_channels() const { return _channels; }

        uint32_t get_current_sec() const {
            if (_sample_rate == 0 || _channels == 0) return 0;
            return _decoded_samples / (_sample_rate * _channels);
        };

    protected:
        // All members are initialised: a decoder that failed open() reports 0, not garbage.
        uint16_t _channels{0};
        uint32_t _sample_rate{0};
        std::atomic<bool> _is_eof{false};
        uint32_t _total_sec{0};  // 0 == unknown duration (not seekable)
        std::atomic<uint32_t> _decoded_samples{0};
    };
}  // namespace Audio