#include "audio_output.h"
#include "decoder_factory.h"
#include "display.h"
#include "encoder.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_button.h"
#include "input_manager.h"
#include "media_manager.h"
#include "player_core.h"
#include "sd_card.h"
#include "web_server.h"

// How long the screen stays lit without any input (encoder or buttons). The first input
// after that only wakes the screen and is NOT passed on to the UI.
static constexpr uint32_t kScreenIdleMs = 60 * 1000;

static Hardware::Display system_display;
static Hardware::Encoder my_encoder(GPIO_NUM_19, GPIO_NUM_22);
static Hardware::Button btn_select(GPIO_NUM_27);
static Hardware::Button btn_play_pause(GPIO_NUM_17);
static Hardware::Button btn_back(GPIO_NUM_16);
static Hardware::SdCard system_sd_card;
static Hardware::AudioOutput system_audio;
static Media::MediaManager global_media;

static Core::Player player(system_audio, global_media);
static WebServer web_server(global_media);

// ---- Composition root ---------------------------------------------------------------------------
// This is the ONLY place that knows the display, the input drivers and the player at the same time.
// The drivers themselves hold no reference to each other (dependency injection via callables).

// Screen power policy: it never sees the encoder or the buttons, they just report activity to it.
static Hardware::ActivityGate screen_gate({
                                              .on_sleep = [] { system_display.set_backlight(false); },
                                              .on_wake = [] { system_display.set_backlight(true); },
                                          },
                                          kScreenIdleMs);

// Buttons -> UI events. This runs on the input task and only posts to a queue; the event is executed
// later INSIDE the LVGL task, so no LVGL lock is needed (or taken) here.
static Hardware::InputManager input(screen_gate, [](const Hardware::InputEvent& e) {
    if (e.kind != Hardware::Button::Event::PRESSED) return;
    switch (e.id) {
    case Hardware::InputId::SELECT:
        player.post_event(Core::UiEvent::SELECT);
        break;
    case Hardware::InputId::PLAY_PAUSE:
        player.post_event(Core::UiEvent::PLAY_PAUSE);
        break;
    case Hardware::InputId::BACK:
        player.post_event(Core::UiEvent::BACK);
        break;
    }
});

extern "C" void app_main(void) {
    ESP_ERROR_CHECK(system_sd_card.init());
    system_display.init();
    system_audio.init();

    ESP_ERROR_CHECK(btn_select.init());
    ESP_ERROR_CHECK(btn_play_pause.init());
    ESP_ERROR_CHECK(btn_back.init());

    web_server.init_softap();
    player.set_wifi_callback([](bool enable, const char* password) {
        if (enable) {
            web_server.start(password);
        } else {
            web_server.stop();
        }
    });

    ESP_ERROR_CHECK(player.init());  // creates the queues and starts the audio task

    // Swallow the first encoder turn on a dark screen. Must be set BEFORE init().
    my_encoder.set_input_gate([] { return screen_gate.on_input(); });

    if (system_display.lock(-1)) {
        my_encoder.init();
        lv_group_t* g = lv_group_create();
        my_encoder.attach_to_group(g);
        player.init_ui(g);

        lv_group_set_editing(g, true);
        system_display.unlock();
    }

    ESP_ERROR_CHECK(input.add_button(Hardware::InputId::SELECT, btn_select));
    ESP_ERROR_CHECK(input.add_button(Hardware::InputId::PLAY_PAUSE, btn_play_pause));
    ESP_ERROR_CHECK(input.add_button(Hardware::InputId::BACK, btn_back));
    ESP_ERROR_CHECK(input.start());
}