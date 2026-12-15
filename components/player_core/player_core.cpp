#include "player_core.h"
#include "lvgl.h"
#include "media_manager.h"
#include <cstdio>
#include <memory>

LV_FONT_DECLARE(roboto_condensed_14)

namespace Core {

    static const char* const TAG = "UI";

    Player::Player(Hardware::AudioOutput& audio, Media::MediaManager& media) : _engine(audio, media), _media(media) {}

    Player::~Player() {
        if (_ui_q) vQueueDelete(_ui_q);
    }

    esp_err_t Player::init() {
        if (!_ui_q) _ui_q = xQueueCreate(kUiQueueLen, sizeof(UiEvent));
        if (!_ui_q) return ESP_ERR_NO_MEM;
        return _engine.start();
    }

    bool Player::post_event(UiEvent ev) { return _ui_q != nullptr && xQueueSend(_ui_q, &ev, 0) == pdPASS; }

    void Player::init_ui(lv_group_t* group) {
        ESP_LOGI("UI", "init_ui started");
        _group = group;

        lv_theme_t* th = lv_theme_default_init(nullptr, lv_palette_main(LV_PALETTE_BLUE),
                                               lv_palette_main(LV_PALETTE_RED), true, &roboto_condensed_14);
        (void)th;

        _menu_scr = lv_screen_active();
        _play_scr = lv_obj_create(nullptr);
        _web_scr = lv_obj_create(nullptr);

        for (lv_obj_t* scr : {_menu_scr, _play_scr, _web_scr}) {
            lv_obj_set_style_bg_color(scr, lv_color_hex(0x011b61), LV_PART_MAIN);
            lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);
        }

        _roller = lv_roller_create(_menu_scr);
        lv_obj_set_width(_roller, 170);
        lv_obj_set_style_text_align(_roller, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_color(_roller, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_bg_color(_roller, lv_color_hex(0x011b61), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(_roller, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_border_width(_roller, 0, LV_PART_MAIN);
        lv_obj_set_style_text_line_space(_roller, 8, LV_PART_MAIN);
        lv_obj_align(_roller, LV_ALIGN_CENTER, 0, 20);
        lv_obj_set_style_outline_width(_roller, 0, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_width(_roller, 0, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_width(_roller, 0, LV_STATE_EDITED);

        _menu_title = lv_label_create(_menu_scr);
        lv_obj_set_style_text_color(_menu_title, lv_color_white(), LV_PART_MAIN);
        lv_obj_align(_menu_title, LV_ALIGN_TOP_MID, 0, 25);

        _track_name = lv_label_create(_play_scr);
        lv_obj_set_width(_track_name, 170);
        lv_label_set_long_mode(_track_name, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
        lv_obj_set_style_bg_opa(_track_name, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_text_color(_track_name, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_align(_track_name, LV_ALIGN_CENTER);

        _time_label = lv_label_create(_play_scr);
        lv_obj_set_style_text_color(_time_label, lv_color_white(), LV_PART_MAIN);
        lv_obj_align(_time_label, LV_ALIGN_BOTTOM_MID, 0, -30);

        if (group != nullptr) {
            lv_group_add_obj(group, _roller);
        }

        _bar = lv_bar_create(_play_scr);
        lv_obj_set_size(_bar, 180, 8);
        lv_obj_align(_bar, LV_ALIGN_BOTTOM_MID, 0, -60);
        lv_bar_set_range(_bar, 0, 1000);
        reset_bar_colour();
        lv_obj_add_flag(_bar, LV_OBJ_FLAG_CLICKABLE);
        if (_group != nullptr) {
            lv_group_add_obj(_group, _bar);
        }
        lv_obj_add_event_cb(_bar, _bar_event_cb, LV_EVENT_KEY, this);
        lv_obj_set_style_outline_width(_bar, 0, LV_STATE_DEFAULT);
        lv_obj_set_style_outline_width(_bar, 0, LV_STATE_FOCUSED);
        lv_obj_set_style_outline_width(_bar, 0, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_width(_bar, 0, LV_STATE_EDITED);

        _wifi_info_label = lv_label_create(_web_scr);
        lv_obj_set_style_text_align(_wifi_info_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_color(_wifi_info_label, lv_color_hex(0x00e5ff), LV_PART_MAIN);
        lv_obj_align(_wifi_info_label, LV_ALIGN_BOTTOM_MID, 0, -12);

        lv_obj_t* web_title = lv_label_create(_web_scr);
        lv_label_set_text(web_title, "Web Manager");
        lv_obj_set_style_text_color(web_title, lv_color_white(), LV_PART_MAIN);
        lv_obj_align(web_title, LV_ALIGN_TOP_MID, 0, 20);

        _qr_code = lv_qrcode_create(_web_scr);
        lv_qrcode_set_size(_qr_code, 115);
        lv_qrcode_set_dark_color(_qr_code, lv_color_black());
        lv_qrcode_set_light_color(_qr_code, lv_color_white());
        lv_obj_set_style_border_color(_qr_code, lv_color_white(), 0);
        lv_obj_set_style_border_width(_qr_code, 4, 0);
        lv_obj_align(_qr_code, LV_ALIGN_CENTER, 0, -12);

        change_ui_state(UIState::MAIN_MENU);
        lv_timer_create(_refresh_timer_cb, kRefreshMs, this);   // redraw progress from the engine snapshot
        lv_timer_create(_events_timer_cb, kEventPollMs, this);  // runs queued button events inside the LVGL task
    }

    void Player::reset_bar_colour() { lv_obj_set_style_bg_color(_bar, lv_color_make(0, 120, 255), LV_PART_INDICATOR); }

    void Player::_refresh_timer_cb(lv_timer_t* timer) {
        auto* self = static_cast<Player*>(lv_timer_get_user_data(timer));
        if (self) {
            self->update_play_ui();
        }
    }

    void Player::_events_timer_cb(lv_timer_t* timer) {
        auto* self = static_cast<Player*>(lv_timer_get_user_data(timer));
        if (!self || !self->_ui_q) return;

        UiEvent ev;
        while (xQueueReceive(self->_ui_q, &ev, 0) == pdPASS) {
            self->dispatch(ev);
        }
    }

    void Player::_bar_event_cb(lv_event_t* e) {
        auto* self = static_cast<Player*>(lv_event_get_user_data(e));
        uint32_t key = lv_event_get_key(e);

        int32_t diff = 0;
        if (key == LV_KEY_RIGHT || key == LV_KEY_UP) {
            diff = 1;
        } else if (key == LV_KEY_LEFT || key == LV_KEY_DOWN) {
            diff = -1;
        }

        if (diff != 0 && self != nullptr) {
            self->on_encoder_turned(diff);
        }
    }

    void Player::dispatch(UiEvent ev) {
        switch (ev) {
        case UiEvent::SELECT:
            on_btn_select_pressed();
            break;
        case UiEvent::PLAY_PAUSE:
            on_btn_play_pause_pressed();
            break;
        case UiEvent::BACK:
            on_btn_back_pressed();
            break;
        }
    }

    void Player::format_time(char* out, size_t cap, uint32_t pos, uint32_t total) {
        const unsigned long p = pos, t = total;
        if (total < 3600) {
            snprintf(out, cap, "%02lu:%02lu / %02lu:%02lu", p / 60, p % 60, t / 60, t % 60);
        } else {
            snprintf(out, cap, "%02lu:%02lu:%02lu / %02lu:%02lu:%02lu", p / 3600, (p % 3600) / 60, p % 60, t / 3600,
                     (t % 3600) / 60, t % 60);
        }
    }

    void Player::on_encoder_turned(int32_t diff) {
        _last_encoder_tick = xTaskGetTickCount();

        if (_play_cntrl_state == PlayControlState::VOLUME) {
            int percent = static_cast<int>(_engine.volume_percent()) + diff * kVolumeStepPercent;
            if (percent > 100) percent = 100;
            if (percent < 0) percent = 0;
            _engine.set_volume_percent(static_cast<uint8_t>(percent));

            _volume_overlay = true;
            _label_shows_time = false;
            lv_obj_set_style_bg_color(_bar, lv_color_hex(0x00e5ff), LV_PART_INDICATOR);
            lv_bar_set_value(_bar, percent * 10, LV_ANIM_OFF);
            lv_label_set_text_fmt(_time_label, "Volume: %d%%", percent);

        } else if (_play_cntrl_state == PlayControlState::SEEK) {

            PlayerStatus st;
            if (!_engine.get_status(st)) return;
            if ((st.state != PlayerState::PLAYING && st.state != PlayerState::PAUSED) || st.total_sec == 0) return;

            if (!_is_seek) {
                _is_seek = true;
                _target_second = static_cast<int32_t>(st.pos_sec);
            }
            _target_second += diff * kSeekStepSec;

            if (_target_second > static_cast<int32_t>(st.total_sec))
                _target_second = static_cast<int32_t>(st.total_sec);
            if (_target_second < 0) _target_second = 0;

            lv_obj_set_style_bg_color(_bar, lv_color_hex(0xff9800), LV_PART_INDICATOR);
            lv_bar_set_value(_bar, static_cast<int32_t>(static_cast<int64_t>(_target_second) * 1000 / st.total_sec),
                             LV_ANIM_OFF);

            char text[48];
            format_time(text, sizeof text, static_cast<uint32_t>(_target_second), st.total_sec);
            lv_label_set_text(_time_label, text);
            _label_shows_time = false;
        }
    }

    void Player::update_play_ui() {
        if (_ui_state != UIState::NOW_PLAYING) return;

        PlayerStatus st;
        if (!_engine.get_status(st)) return;

        const TickType_t now = xTaskGetTickCount();

        // 1. The user is dialling a seek position: once the encoder has been idle, commit it.
        if (_is_seek) {
            if (static_cast<TickType_t>(now - _last_encoder_tick) > pdMS_TO_TICKS(kSeekCommitMs)) {
                if (_engine.seek(static_cast<uint32_t>(_target_second))) {
                    ++_seek_sent;  // counted only when the command was really queued
                    _is_seek = false;
                    reset_bar_colour();
                    _label_shows_time = false;
                }  // queue full: keep _is_seek and retry on the next tick
            }
            return;
        }

        // 2. A committed seek has not been processed yet: keep the dialled position on screen.
        //    The engine counts every SEEK it processes (even a rejected one), so this can never get stuck.
        if (st.seek_seq != _seek_sent) return;

        // 3. The volume read-out stays up for kVolumeOverlayMs after the last turn.
        if (_volume_overlay) {
            if (static_cast<TickType_t>(now - _last_encoder_tick) < pdMS_TO_TICKS(kVolumeOverlayMs)) return;
            _volume_overlay = false;
            reset_bar_colour();
            _label_shows_time = false;
        }

        // 4. A command failed. If another track keeps playing, say so briefly; the snapshot's error_seq
        //    changes exactly once per failure, so the message is shown once and then goes away by itself.
        if (st.error_seq != _shown_error_seq) {
            _shown_error_seq = st.error_seq;
            if (st.state == PlayerState::PLAYING || st.state == PlayerState::PAUSED) {
                lv_label_set_text(_time_label, "Can't play this file");
                _label_shows_time = false;
                _error_overlay = true;
                _error_until = now + pdMS_TO_TICKS(kErrorOverlayMs);
                return;
            }
        }
        if (_error_overlay) {
            if (static_cast<int32_t>(_error_until - now) > 0) return;  // wrap-safe "still in the future"
            _error_overlay = false;
            _label_shows_time = false;
        }

        // 5. Nothing playable.
        if (st.state == PlayerState::ERROR) {
            if (!_error_shown) {
                lv_label_set_text(_time_label, "Can't play this file");
                _error_shown = true;
                _label_shows_time = false;
            }
            return;
        }
        _error_shown = false;
        if (st.state != PlayerState::PLAYING && st.state != PlayerState::PAUSED) return;

        // 6. Redraw only what changed.
        if (st.track_seq != _shown_track_seq) {
            lv_label_set_text(_track_name,
                              st.title);  // title travels in the snapshot: no SD directory scan in the UI task
            _shown_track_seq = st.track_seq;
        }
        if (!_label_shows_time || st.pos_sec != _shown_pos || st.total_sec != _shown_total) {
            char text[48];
            format_time(text, sizeof text, st.pos_sec, st.total_sec);
            lv_label_set_text(_time_label, text);
            if (st.total_sec > 0) {
                lv_bar_set_value(_bar, static_cast<int32_t>(static_cast<uint64_t>(st.pos_sec) * 1000 / st.total_sec),
                                 LV_ANIM_OFF);
            }
            _shown_pos = st.pos_sec;
            _shown_total = st.total_sec;
            _label_shows_time = true;
        }
    }

    //  Navigation

    void Player::change_ui_state(UIState state) {
        switch (state) {
        case UIState::MAIN_MENU: {
            lv_screen_load(_menu_scr);

            lv_label_set_text(_menu_title, "Main Menu");
            lv_roller_set_options(_roller, "Playlists\nWeb Manager", LV_ROLLER_MODE_NORMAL);

            if (_group) {
                lv_group_focus_obj(_roller);
                lv_group_set_editing(_group, true);
            }
            break;
        }

        case UIState::SELECT_PLAYLIST: {
            lv_screen_load(_menu_scr);

            lv_label_set_text(_menu_title, "Playlists");

            auto playlists = std::make_unique<char[]>(2048);
            playlists[0] = '\0';
            _media.get_playlists_string(playlists.get(), 2048);
            lv_roller_set_options(_roller, playlists.get(), LV_ROLLER_MODE_NORMAL);

            if (_group) {
                lv_group_focus_obj(_roller);
                lv_group_set_editing(_group, true);
            }
            break;
        }

        case UIState::SELECT_TRACK: {
            lv_screen_load(_menu_scr);

            lv_label_set_text(_menu_title, "Tracks");

            auto tracks = std::make_unique<char[]>(4096);
            tracks[0] = '\0';
            _media.get_track_string(_browsing_playlist, tracks.get(), 4096);
            lv_roller_set_options(_roller, tracks.get(), LV_ROLLER_MODE_NORMAL);

            if (_group) {
                lv_group_focus_obj(_roller);
                lv_group_set_editing(_group, true);
            }
            break;
        }

        case UIState::NOW_PLAYING: {
            lv_screen_load(_play_scr);
            _is_seek = false;
            _volume_overlay = false;
            _error_overlay = false;
            _error_shown = false;
            _label_shows_time = false;
            _shown_pos = UINT32_MAX;
            _shown_total = UINT32_MAX;
            reset_bar_colour();
            if (_group) {
                lv_group_focus_obj(_bar);
                lv_group_set_editing(_group, true);
            }
            break;
        }

        case UIState::WEB_SERVER: {
            lv_screen_load(_web_scr);
            break;
        }
        }
        _ui_state = state;
        ESP_LOGI("UI", "UI state changed to %d", (int)state);
    }

    void Player::on_btn_play_pause_pressed() {
        if (!_engine.toggle_pause()) {
            ESP_LOGW(TAG, "Command queue is full: play/pause dropped");
        }
    }

    void Player::on_btn_back_pressed() {
        switch (_ui_state) {
        case UIState::NOW_PLAYING:
            change_ui_state(UIState::SELECT_TRACK);
            break;
        case UIState::SELECT_TRACK:
            change_ui_state(UIState::SELECT_PLAYLIST);
            break;
        case UIState::WEB_SERVER: {
            if (_wifi_cb) _wifi_cb(false, nullptr);
            change_ui_state(UIState::MAIN_MENU);
            break;
        }
        case UIState::SELECT_PLAYLIST:
            change_ui_state(UIState::MAIN_MENU);
            break;
        default:
            break;
        }
    }

    void Player::generate_wifi_password() {
        uint32_t rand_numb = esp_random();

        for (int i = 0; i < WIFI_PASSWORD_LEN; i++) {
            _wifi_password[i] = '0' + (rand_numb % 10);
            rand_numb /= 10;
        }
        _wifi_password[WIFI_PASSWORD_LEN] = '\0';
    }

    void Player::on_btn_select_pressed() {
        switch (_ui_state) {
        case UIState::MAIN_MENU: {
            uint32_t index = lv_roller_get_selected(_roller);

            if (index == 0) change_ui_state(UIState::SELECT_PLAYLIST);
            if (index == 1) {
                if (!_engine.stop()) {
                    ESP_LOGW(TAG, "Command queue is full: stop dropped");
                }

                if (!_password_generated) {
                    generate_wifi_password();
                    lv_label_set_text_fmt(_wifi_info_label, "Pass: %s\n192.168.4.1", _wifi_password);
                    char qr_payload[128];

                    int len =
                        snprintf(qr_payload, sizeof(qr_payload), "WIFI:S:%s;T:WPA;P:%s;;", WIFI_SSID, _wifi_password);
                    if (len > 0) {
                        lv_qrcode_update(_qr_code, qr_payload, len);
                    }
                    _password_generated = true;
                }

                if (_wifi_cb) _wifi_cb(true, _wifi_password);

                change_ui_state(UIState::WEB_SERVER);
            }
            break;
        }
        case UIState::SELECT_PLAYLIST: {
            uint32_t index = lv_roller_get_selected(_roller);
            if (!_media.get_playlist_name(index, _browsing_playlist, sizeof(_browsing_playlist))) {
                ESP_LOGW(TAG, "Playlist %lu is not available", (unsigned long)index);
                break;
            }
            change_ui_state(UIState::SELECT_TRACK);
            break;
        }
        case UIState::SELECT_TRACK: {
            uint32_t index = lv_roller_get_selected(_roller);

            if (!_engine.play(_browsing_playlist, index)) {
                ESP_LOGW(TAG, "Could not queue playback of track %lu", (unsigned long)index);
                break;  // stay on the list instead of showing an empty "Now playing"
            }
            change_ui_state(UIState::NOW_PLAYING);
            break;
        }
        case UIState::NOW_PLAYING: {
            _play_cntrl_state =
                (_play_cntrl_state == PlayControlState::VOLUME) ? PlayControlState::SEEK : PlayControlState::VOLUME;
            if (_volume_overlay) {
                _volume_overlay = false;
                reset_bar_colour();
            }
            _label_shows_time = false;
            break;
        }

        default:
            break;
        }
    }
}  // namespace Core