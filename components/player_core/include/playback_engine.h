#pragma once
#include "audio_output.h"
#include "decoder_factory.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "media_manager.h"
#include "player_types.h"
#include <array>
#include <atomic>
#include <memory>

namespace Core {

    // Audio pipeline (SD -> decoder -> volume -> I2S) running on a dedicated FreeRTOS task.
    //
    // Threading:
    //   Decoder and playback state are touched only from the engine task.
    //   External API uses a non-blocking command queue, a length-1 status mailbox
    //   (PlayerStatus snapshot), and atomic volume.
    //
    // State machine ('-' = ignored; opening a track stops the previous decoder first to save RAM):
    //             PLAY_INDEX           TOGGLE_PAUSE  NEXT / PREV (if ctx)  SEEK  STOP
    //   STOPPED   -> PLAYING | ERROR   -             -> PLAYING | STOPPED  -     -
    //   PLAYING   -> PLAYING | ERROR   -> PAUSED     -> PLAYING | STOPPED  stay  -> STOPPED
    //   PAUSED    -> PLAYING | ERROR   -> PLAYING    -> PLAYING | STOPPED  stay  -> STOPPED
    //   ERROR     -> PLAYING | ERROR   -             -> PLAYING | STOPPED  -     -> STOPPED
    //   EOF triggers NEXT (skips bad files, wraps around to track 0).
    class PlaybackEngine {
    public:
        PlaybackEngine(Hardware::AudioOutput& audio, Media::MediaManager& media);
        ~PlaybackEngine();
        PlaybackEngine(const PlaybackEngine&) = delete;
        PlaybackEngine& operator=(const PlaybackEngine&) = delete;

        // Creates the queues and the engine task. Idempotent.
        esp_err_t start();
        // Stops and joins the engine task (tests / orderly teardown). Never call it from the engine task.
        void shutdown();

        // ---- thread-safe API: callable from any task, never blocks ----------------------------
        bool send(const PlayerMessage& msg);
        bool play(const char* playlist,
                  size_t track_index);  // false: name too long (never opens a wrong folder) or queue full
        bool toggle_pause();
        bool next();
        bool prev();
        bool seek(uint32_t sec);
        bool stop();

        void set_volume_percent(uint8_t percent);  // 0..100
        uint8_t volume_percent() const { return _volume_pct.load(std::memory_order_relaxed); }

        // Copies the latest snapshot. false only before start().
        bool get_status(PlayerStatus& out) const;

        static constexpr size_t kChunkSamples = 4096;          // 2048 stereo frames = 46 ms @ 44.1 kHz
        static constexpr uint8_t kDefaultVolumePercent = 100;

    private:
        enum class StartResult : uint8_t { OK, NO_SUCH_TRACK, BAD_FILE };

        static constexpr UBaseType_t kCmdQueueLen = 10;
        static constexpr uint32_t kTaskStackBytes = 24 * 1024;  // minimp3 keeps ~16 KB of scratch on the stack
        static constexpr UBaseType_t kTaskPriority = 5;
        static constexpr BaseType_t kTaskCore = 1;
        static constexpr unsigned kMaxAdvanceAttempts = 16;

        static void task_entry(void* self);
        void run();
        bool on_engine_task() const;

        // ======================= engine task only =================================================
        void handle(const PlayerMessage& msg);
        void pump();
        StartResult try_start(const char* playlist, uint32_t index);
        void advance(int direction);
        void seek_to(uint32_t sec);
        void stop_playback();
        void set_paused(bool paused);
        void pause_output();
        void resume_output();
        void set_context(const char* playlist, uint32_t index);
        void apply_volume(int16_t* pcm, size_t samples) const;
        void publish();

        std::unique_ptr<Audio::IAudioDecoder> _decoder;
        PlayerState _state{PlayerState::STOPPED};
        PlayerError _error{PlayerError::NONE};
        char _playlist[kNameMax]{};
        uint32_t _index{0};
        bool _have_context{false};
        char _title[kTitleMax]{};
        uint32_t _track_seq{0};
        uint32_t _seek_seq{0};
        uint32_t _error_seq{0};
        uint32_t _last_pub_pos{0};
        bool _out_paused{false};  // mirrors the I2S channel (init() leaves it enabled)
        std::array<int16_t, kChunkSamples> _pcm{};
        // ==========================================================================================

        Hardware::AudioOutput& _audio;  // only ever called from the engine task
        Media::MediaManager& _media;

        QueueHandle_t _cmd_q{nullptr};     // many producers -> engine
        QueueHandle_t _status_q{nullptr};  // engine -> many readers (length 1, overwrite)
        std::atomic<uint8_t> _volume_pct{kDefaultVolumePercent};
        std::atomic<int32_t> _gain_q15{32768};  // 32768 == unity

        std::atomic<bool> _started{false};
        std::atomic<bool> _quit{false};
        std::atomic<TaskHandle_t> _task{nullptr};
        TaskHandle_t _joiner{nullptr};
    };

}  // namespace Core
