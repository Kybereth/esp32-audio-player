#pragma once
#include "app_config.h"
#include "audio_output.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "media_manager.h"
#include "playback_engine.h"
#include "player_types.h"
#include <cstdint>
#include <cstring>
#include <functional>

namespace Core {

    enum class UIState { MAIN_MENU, SELECT_PLAYLIST, SELECT_TRACK, NOW_PLAYING, WEB_SERVER };

    enum class PlayControlState { VOLUME, SEEK };

    // User-interface controller. The audio pipeline lives in PlaybackEngine; this class only
    // draws, navigates and sends commands.
    //
    // THREADING CONTRACT
    //  * After init_ui(), every member in the "LVGL task only" section is touched ONLY from
    //    LVGL callbacks (timers / key events), which esp_lvgl_port runs with the LVGL mutex held.
    //  * The input layer must not call UI code. It calls post_event(), which is thread-safe and
    //    non-blocking; the event is executed later by an lv_timer inside the LVGL task.
    //  * The decoder is never reachable from here: playback data arrives as PlayerStatus snapshots.
    //  * Player must outlive the LVGL timers it registers (program-lifetime object).
    class Player {
    public:
        using WifiCallback = std::function<void(bool enable, const char* password)>;

        Player(Hardware::AudioOutput& audio, Media::MediaManager& media);
        ~Player();
        Player(const Player&) = delete;
        Player& operator=(const Player&) = delete;

        void set_wifi_callback(WifiCallback cb) { _wifi_cb = std::move(cb); }

        // Creates the UI event queue and starts the playback engine task.
        esp_err_t init();

        // Builds the screens. Call once, with the LVGL lock held.
        void init_ui(lv_group_t* group);

        // Thread-safe, non-blocking. false: the event was NOT queued (queue full / not initialised).
        bool post_event(UiEvent ev);

        PlaybackEngine& engine() { return _engine; }

    private:
        static constexpr UBaseType_t kUiQueueLen = 8;
        static constexpr uint32_t kEventPollMs = 20;
        static constexpr uint32_t kRefreshMs = 100;
        static constexpr int32_t kSeekStepSec = 5;
        static constexpr int kVolumeStepPercent = 5;
        static constexpr uint32_t kSeekCommitMs = 400;
        static constexpr uint32_t kVolumeOverlayMs = 1500;
        static constexpr uint32_t kErrorOverlayMs = 2000;

        PlaybackEngine _engine;
        Media::MediaManager& _media;
        WifiCallback _wifi_cb;
        QueueHandle_t _ui_q{nullptr};

        static void _bar_event_cb(lv_event_t* e);
        static void _refresh_timer_cb(lv_timer_t* timer);
        static void _events_timer_cb(lv_timer_t* timer);

        // ---- everything below: LVGL task only ------------------------------------------
        void dispatch(UiEvent ev);
        void on_btn_select_pressed();
        void on_btn_play_pause_pressed();
        void on_btn_back_pressed();
        void on_encoder_turned(int32_t diff);
        void update_play_ui();
        void change_ui_state(UIState state);
        void generate_wifi_password();
        void reset_bar_colour();
        static void format_time(char* out, size_t cap, uint32_t pos, uint32_t total);

        UIState _ui_state{UIState::MAIN_MENU};
        PlayControlState _play_cntrl_state{PlayControlState::VOLUME};

        lv_group_t* _group{nullptr};
        lv_obj_t* _menu_scr{nullptr};
        lv_obj_t* _play_scr{nullptr};
        lv_obj_t* _web_scr{nullptr};
        lv_obj_t* _roller{nullptr};
        lv_obj_t* _menu_title{nullptr};
        lv_obj_t* _track_name{nullptr};
        lv_obj_t* _time_label{nullptr};
        lv_obj_t* _bar{nullptr};
        lv_obj_t* _wifi_info_label{nullptr};
        lv_obj_t* _qr_code{nullptr};

        char _browsing_playlist[kNameMax]{};
        char _wifi_password[WIFI_PASSWORD_LEN + 1]{};
        bool _password_generated{false};

        // Seek / volume interaction. Seeks are committed after the encoder has been idle.
        bool _is_seek{false};  // the user is dialling a position
        int32_t _target_second{0};
        TickType_t _last_encoder_tick{0};
        bool _volume_overlay{false};  // the label currently shows "Volume: x%"
        uint32_t _seek_sent{0};       // SEEK commands that were really queued
        // Progress shown on screen, so unchanged values are not redrawn every 100 ms.
        uint32_t _shown_track_seq{0};
        uint32_t _shown_pos{UINT32_MAX};
        uint32_t _shown_total{UINT32_MAX};
        bool _label_shows_time{false};
        bool _error_shown{false};
        uint32_t _shown_error_seq{0};
        bool _error_overlay{false};  // transient "can't play" message while another track keeps playing
        TickType_t _error_until{0};
    };
}  // namespace Core