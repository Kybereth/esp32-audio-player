#pragma once
#include "driver/i2s_std.h"
#include <cstddef>
#include <cstdint>

namespace Audio {
    class IAudioDecoder;
}

namespace Hardware {
    class AudioOutput {
    public:
        void init();

        void reconfigure(uint32_t sample_rate);
        bool play(Audio::IAudioDecoder* decoder);
        void pause();
        void resume();
        void test();
        size_t write(int16_t* buffer, size_t size);
        void flush();

    private:
        i2s_chan_handle_t _tx_handle;
        bool _is_initialized;
    };
}  // namespace Hardware