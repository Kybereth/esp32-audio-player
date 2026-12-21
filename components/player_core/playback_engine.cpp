#include "playback_engine.h"
#include "esp_log.h"
#include <algorithm>
#include <cassert>
#include <cstring>

namespace Core {

    static const char* const TAG = "PLAYER";

// Debug guard for the threading contract: engine-private state is only touched on the engine task.
#define ENGINE_TASK_ONLY() assert(on_engine_task())

    PlaybackEngine::PlaybackEngine(Hardware::AudioOutput& audio, Media::MediaManager& media)
        : _audio(audio), _media(media) {
        set_volume_percent(kDefaultVolumePercent);
    }

    PlaybackEngine::~PlaybackEngine() {
        shutdown();
        if (_cmd_q) vQueueDelete(_cmd_q);
        if (_status_q) vQueueDelete(_status_q);
    }

    // ======================================================================================
    //  Any task
    // ======================================================================================

    esp_err_t PlaybackEngine::start() {
        if (_started.load()) return ESP_OK;

        if (!_cmd_q) _cmd_q = xQueueCreate(kCmdQueueLen, sizeof(PlayerMessage));
        if (!_status_q) _status_q = xQueueCreate(1, sizeof(PlayerStatus));
        if (!_cmd_q || !_status_q) return ESP_ERR_NO_MEM;

        const PlayerStatus initial{};  // consumers get a valid STOPPED snapshot from the start
        xQueueOverwrite(_status_q, &initial);

        _quit.store(false);
        _joiner = nullptr;
        _started.store(true);
        if (xTaskCreatePinnedToCore(&PlaybackEngine::task_entry, "audio_task", kTaskStackBytes, this, kTaskPriority,
                                    nullptr, kTaskCore) != pdPASS) {
            _started.store(false);
            return ESP_ERR_NO_MEM;
        }
        return ESP_OK;
    }

    void PlaybackEngine::shutdown() {
        if (!_started.load()) return;
        assert(!on_engine_task());
        _joiner = xTaskGetCurrentTaskHandle();  // publish BEFORE signalling
        _quit.store(true);
        if (_cmd_q) {                    // wake a task blocked in xQueueReceive(portMAX_DELAY)
            const PlayerMessage wake{};  // cmd = STOP
            xQueueSend(_cmd_q, &wake, 0);
        }
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));  // the task notifies on exit
        _joiner = nullptr;
    }

    bool PlaybackEngine::send(const PlayerMessage& msg) {
        return _cmd_q != nullptr && xQueueSend(_cmd_q, &msg, 0) == pdPASS;
    }

    bool PlaybackEngine::play(const char* playlist, size_t track_index) {
        PlayerMessage m;
        m.cmd = PlayerCmd::PLAY_INDEX;
        m.track_index = static_cast<uint32_t>(track_index);
        if (!copy_name(m.playlist, sizeof m.playlist, playlist)) {
            ESP_LOGE(TAG, "Playlist name is too long (limit %u bytes), not starting playback",
                     (unsigned)(kNameMax - 1));
            return false;
        }
        return send(m);
    }

    bool PlaybackEngine::toggle_pause() {
        PlayerMessage m;
        m.cmd = PlayerCmd::TOGGLE_PAUSE;
        return send(m);
    }
    bool PlaybackEngine::next() {
        PlayerMessage m;
        m.cmd = PlayerCmd::NEXT;
        return send(m);
    }
    bool PlaybackEngine::prev() {
        PlayerMessage m;
        m.cmd = PlayerCmd::PREV;
        return send(m);
    }
    bool PlaybackEngine::stop() {
        PlayerMessage m;
        m.cmd = PlayerCmd::STOP;
        return send(m);
    }
    bool PlaybackEngine::seek(uint32_t sec) {
        PlayerMessage m;
        m.cmd = PlayerCmd::SEEK;
        m.seek_sec = sec;
        return send(m);
    }

    void PlaybackEngine::set_volume_percent(uint8_t percent) {
        if (percent > 100) percent = 100;
        _volume_pct.store(percent, std::memory_order_relaxed);
        _gain_q15.store(static_cast<int32_t>(percent) * 32768 / 100, std::memory_order_relaxed);
    }

    bool PlaybackEngine::get_status(PlayerStatus& out) const {
        return _status_q != nullptr && xQueuePeek(_status_q, &out, 0) == pdPASS;
    }

    // ======================================================================================
    //  Engine task
    // ======================================================================================

    void PlaybackEngine::task_entry(void* self) {
        static_cast<PlaybackEngine*>(self)->run();
        vTaskDelete(nullptr);
    }

    bool PlaybackEngine::on_engine_task() const { return _task.load() == xTaskGetCurrentTaskHandle(); }

    void PlaybackEngine::run() {
        _task.store(xTaskGetCurrentTaskHandle());  // written by the task itself: no start-up race

        while (!_quit.load()) {
            PlayerMessage msg;
            // PLAYING: poll the queue between chunks. Otherwise sleep until a command arrives.
            const TickType_t wait = (_state == PlayerState::PLAYING) ? 0 : portMAX_DELAY;
            if (xQueueReceive(_cmd_q, &msg, wait) == pdPASS) {
                handle(msg);
            }
            if (_quit.load()) break;
            if (_state == PlayerState::PLAYING) {
                pump();
            }
        }

        // The decoder is destroyed on the task that created it.
        _decoder.reset();
        _state = PlayerState::STOPPED;
        _task.store(nullptr);
        _started.store(false);
        if (TaskHandle_t joiner = _joiner) xTaskNotifyGive(joiner);
    }

    void PlaybackEngine::handle(const PlayerMessage& msg) {
        ENGINE_TASK_ONLY();

        switch (msg.cmd) {
        case PlayerCmd::PLAY_INDEX: {
            const bool loaded = (_decoder != nullptr && (_state == PlayerState::PLAYING || _state == PlayerState::PAUSED));
            const bool same_track = (_have_context && msg.track_index == _index && std::strncmp(msg.playlist, _playlist, kNameMax) == 0);

            if (loaded && same_track){
                if (_state == PlayerState::PAUSED){
                    set_paused(false);
                }
                break;
            }


            const StartResult r = try_start(msg.playlist, msg.track_index);
            if (r != StartResult::OK) {
                _error = (r == StartResult::NO_SUCH_TRACK) ? PlayerError::NO_SUCH_TRACK : PlayerError::OPEN_FAILED;
                ++_error_seq;     // the UI shows a message even if the current track keeps playing
                if (!_decoder) {  // nothing is playing: remember where the user was heading,
                    set_context(msg.playlist, msg.track_index);  // so NEXT/PREV continue from there
                    _state = PlayerState::ERROR;
                }  // else: the current track simply keeps playing
            }
            break;
        }
        case PlayerCmd::NEXT:
            if (_have_context) advance(+1);
            break;
        case PlayerCmd::PREV:
            if (_have_context) advance(-1);
            break;
        case PlayerCmd::TOGGLE_PAUSE:
            if (_state == PlayerState::PLAYING)
                set_paused(true);
            else if (_state == PlayerState::PAUSED)
                set_paused(false);
            break;  // STOPPED / ERROR: nothing to pause
        case PlayerCmd::SEEK:
            ++_seek_seq;  // ALWAYS: the UI waits for this counter, so it can never get stuck
            if (_decoder && (_state == PlayerState::PLAYING || _state == PlayerState::PAUSED)) {
                seek_to(msg.seek_sec);
            }
            break;
        case PlayerCmd::STOP:
            stop_playback();
            break;
        }
        publish();
    }

    void PlaybackEngine::pump() {
        ENGINE_TASK_ONLY();

        if (!_decoder || _decoder->is_eof()) {  // end of track
            advance(+1);
            publish();
            return;
        }

        const size_t samples = _decoder->decode(_pcm.data(), kChunkSamples);
        if (samples > 0) {
            apply_volume(_pcm.data(), samples);
            _audio.write(_pcm.data(), samples * sizeof(int16_t));
        } else if (!_decoder->is_eof()) {
            vTaskDelay(1);  // a decoder that yields nothing but is not at EOF must not spin the core
        }

        if (_decoder && _decoder->get_current_sec() != _last_pub_pos) {
            publish();  // about once per second
        }
    }

    PlaybackEngine::StartResult PlaybackEngine::try_start(const char* playlist, uint32_t index) {
        ENGINE_TASK_ONLY();

        char path[kPathMax];
        if (!_media.get_track_path(playlist, index, path, sizeof(path))) {
            return StartResult::NO_SUCH_TRACK;
        }
        /*
        // IDEA: Open the NEW decoder on the side so current playback remains untouched until it succeeds.
        std::unique_ptr<Audio::IAudioDecoder> next = Audio::DecoderFactory::create(path);
        if (!next || !next->open(path)) {
            ESP_LOGW(TAG, "Can't open track: %s", path);
            return StartResult::BAD_FILE;
        }
        */

        if (_decoder) {
            stop_playback();
        }
        std::unique_ptr<Audio::IAudioDecoder> next = Audio::DecoderFactory::create(path);

        if (!next || !next->open(path)) {
            ESP_LOGW(TAG, "Can't open track: %s", path);
            return StartResult::BAD_FILE;
        }
        _decoder = std::move(next);
        _audio.reconfigure(_decoder->get_sample_rate());  // also re-enables the I2S channel
        _out_paused = false;
        _audio.flush();

        set_context(playlist, index);
        const char* slash = std::strrchr(path, '/');
        copy_name(_title, sizeof _title, slash ? slash + 1 : path);  // same text MediaManager::get_track_name() returns
        ++_track_seq;
        _error = PlayerError::NONE;
        _state = PlayerState::PLAYING;
        _last_pub_pos = 0;

        ESP_LOGI("AUDIO", "Playing audio at %lu Hz, (file: %s)", (unsigned long)_decoder->get_sample_rate(), path);
        return StartResult::OK;
    }

    void PlaybackEngine::advance(int direction) {
        ENGINE_TASK_ONLY();

        // Local copy: a successful try_start() rewrites _playlist
        char playlist[kNameMax];
        copy_name(playlist, sizeof playlist, _playlist);

        uint32_t idx = (direction > 0) ? _index + 1 : (_index > 0 ? _index - 1 : 0);
        bool wrapped = false;
        PlayerError why = PlayerError::NOTHING_PLAYABLE;

        for (unsigned attempt = 0; attempt < kMaxAdvanceAttempts; ++attempt) {
            const StartResult r = try_start(playlist, idx);
            if (r == StartResult::OK) return;

            if (r == StartResult::NO_SUCH_TRACK) {  // past the last track (or the playlist is empty)
                why = PlayerError::NO_SUCH_TRACK;
                if (direction > 0 && idx != 0 && !wrapped) {
                    idx = 0;
                    wrapped = true;
                    continue;
                }  // loop to the first track
                break;
            }

            why = PlayerError::OPEN_FAILED;  // a corrupt/unsupported file: skip it and keep going
            if (direction > 0)
                ++idx;
            else if (idx > 0)
                --idx;
            else
                break;
        }

        stop_playback();
        _error = why;
        ++_error_seq;
    }

    void PlaybackEngine::seek_to(uint32_t sec) {
        ENGINE_TASK_ONLY();
        if (!_out_paused) _audio.flush();  // drop what is already queued for the old position
        if (!_decoder->seek(sec)) {
            ESP_LOGW(TAG, "seek to %lu s rejected", (unsigned long)sec);
        }
        _last_pub_pos = UINT32_MAX;  // force a position update
    }

    void PlaybackEngine::stop_playback() {
        ENGINE_TASK_ONLY();
        if (!_out_paused) _audio.flush();
        pause_output();
        _decoder.reset();
        _state = PlayerState::STOPPED;
        _error = PlayerError::NONE;
    }

    void PlaybackEngine::set_paused(bool paused) {
        ENGINE_TASK_ONLY();
        if (paused) {
            pause_output();
            _state = PlayerState::PAUSED;
        } else {
            resume_output();
            _state = PlayerState::PLAYING;
        }
    }

    // i2s_channel_disable()/enable() on a channel that is already in that state is an error; mirror the real state.
    void PlaybackEngine::pause_output() {
        if (!_out_paused) {
            _audio.pause();
            _out_paused = true;
        }
    }
    void PlaybackEngine::resume_output() {
        if (_out_paused) {
            _audio.resume();
            _out_paused = false;
        }
    }

    void PlaybackEngine::set_context(const char* playlist, uint32_t index) {
        if (playlist != _playlist) {  // never copy a buffer onto itself
            copy_name(_playlist, sizeof _playlist, playlist);
        }
        _index = index;
        _have_context = true;
    }

    void PlaybackEngine::apply_volume(int16_t* pcm, size_t samples) const {
        const int32_t gain = _gain_q15.load(std::memory_order_relaxed);
        if (gain >= 32768) return;  // unity: bit-exact, skip the loop
        for (size_t i = 0; i < samples; ++i) {
            pcm[i] = static_cast<int16_t>((static_cast<int32_t>(pcm[i]) * gain + 16384) >> 15);
        }
    }

    void PlaybackEngine::publish() {
        ENGINE_TASK_ONLY();
        PlayerStatus s;
        s.state = _state;
        s.error = _error;
        if (_decoder) {
            s.pos_sec = _decoder->get_current_sec();
            s.total_sec = _decoder->get_total_sec();
        }
        s.track_index = _index;
        s.track_seq = _track_seq;
        s.seek_seq = _seek_seq;
        s.error_seq = _error_seq;
        std::memcpy(s.title, _title, sizeof s.title);
        _last_pub_pos = s.pos_sec;
        xQueueOverwrite(_status_q, &s);  // never blocks, never full
    }

}  // namespace Core
