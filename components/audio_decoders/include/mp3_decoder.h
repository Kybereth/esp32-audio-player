#pragma once
#include "i_audio_decoder.h"
#include "minimp3.h"
#include "scoped_handles.h"
#include <cstddef>
#include <cstdint>
#include <memory>

namespace Audio {
    // MP3 decoder wrapper around minimp3
    class Mp3Decoder final : public IAudioDecoder {
    public:
        Mp3Decoder() = default;

        bool open(const char* file_path) override;
        size_t decode(int16_t* pcm_buffer, size_t max_samples) override;
        bool seek(size_t seek_sec) override;

    private:
        void close();

        void refill();
        // Decodes the next frame into _pcm.
        // >0: samples per channel produced; 0: no PCM but progress was made; <0: no more audio.
        int step(mp3dec_frame_info_t& info);

        static constexpr size_t kInputBufSize = 8 * 1024;
        // Refill threshold. It must be smaller than the buffer and larger than the biggest frame minimp3 can ask for
        // (free-format: 2304 B) so that "frame incomplete" always means "read more".
        static constexpr size_t kRefillBelow = 4 * 1024;
        static_assert(kRefillBelow < kInputBufSize, "refill threshold must fit in the buffer");
        static_assert(kRefillBelow > 2304 + 4, "threshold must exceed the largest MP3 frame");

        FilePtr _file;
        std::unique_ptr<uint8_t[]> _buf;  // raw bytes from sdcard. kInputBufSize bytes, allocated in open()
        size_t _pos{0};                   // unread window is [_pos, _end) from raw buffer
        size_t _end{0};
        bool _src_eof{true};  // the FILE has nothing more to give

        mp3dec_t _dec{};
        int16_t _pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]{};
        size_t _pcm_pos{0};  // decoded-but-undelivered samples: [_pcm_pos, _pcm_len)
        size_t _pcm_len{0};

        size_t _data_offset{0};
        size_t _audio_size{0};
    };
}  // namespace Audio