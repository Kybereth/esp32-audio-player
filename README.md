# esp32-audio-player

Standalone audio player firmware for the dual-core ESP32, written in C++17 on ESP-IDF and FreeRTOS. It plays `WAV`, `MP3`, and `OGG Vorbis` tracks from a FAT32 microSD card over I2S, renders an LVGL interface controlled by a rotary encoder and three push buttons, and exposes an on-demand Wi-Fi SoftAP web manager for uploading and organizing music.

## System Architecture

Real-time audio decoding and UI rendering are pinned to separate CPU cores so SPI display transfers or SD directory scans don't cause I2S buffer underruns. UI code never holds a pointer to an active decoder — commands go into a FreeRTOS queue (`PlayerMessage`), and playback state comes back via a single-slot snapshot mailbox (`xQueueOverwrite` / `xQueuePeek`).

```mermaid
flowchart TD
    subgraph Input["Input & Power (Unpinned)"]
        BTN["3x GPIO Buttons"] --> IM["input_task (Prio 4)"]
        IM --> GATE["ActivityGate<br/>(60s Idle / Wake)"]
    end

    subgraph Core0["Core 0 — UI & Control"]
        ENC["Rotary Encoder<br/>(HW PCNT)"] --> LVGL["lvgl_task (Prio 5)"]
        LVGL -.-> GATE
        GATE -.->|"Backlight GPIO"| LCD["SPI3 Display"]
        LVGL -->|"SPI3 + DMA"| LCD
    end

    subgraph Core1["Core 1 — Audio Pipeline"]
        SD["microSD FAT32<br/>(SPI2 + DMA)"] <--> AUDIO["audio_task (Prio 5)"]
        AUDIO -->|"Q15 Gain + I2S DMA"| DAC["External I2S DAC"]
    end

    subgraph Web["On-Demand Web Manager"]
        HTTP["HTTP Server +<br/>dns_task (UDP 53)"] <-->|"Chunked JSON / Upload"| SD
    end

    IM -->|"_ui_q (UiEvent)"| LVGL
    LVGL -->|"_cmd_q (PlayerMessage)"| AUDIO
    AUDIO -->|"_status_q (PlayerStatus)"| LVGL
    LVGL -.->|"Start / Stop SoftAP"| HTTP
```

### FreeRTOS Tasks

| Task | Core | Priority | Stack | Role |
| :--- | :---: | :---: | :---: | :--- |
| `audio_task` | Core 1 | 5 | 24 KB | `PlaybackEngine`: reads SD chunks, decodes WAV/MP3/OGG, scales volume in Q15, writes to I2S DMA, updates `PlayerStatus`. |
| `lvgl_task` | Core 0 | 5 | 8 KB | Managed by `esp_lvgl_port`: renders UI, reads PCNT encoder, drains `_ui_q` (20 ms), refreshes progress bar (100 ms). |
| `input_task` | Any | 4 | 4 KB | Polls GPIO buttons on a fixed 10 ms `xTaskDelayUntil` loop (30 ms debounce, 800 ms long press), feeds `ActivityGate`. |
| `dns_task` | Any | 5 | 2 KB | Spawned only while Web Manager is active; answers DNS queries on UDP 53 with `192.168.4.1` for captive portal redirect. |

### Implementation Notes

- **Stack & heap budgeting:** `audio_task` uses a 24 KB stack because `minimp3` allocates ~16 KB of scratch memory on the stack. Switching tracks destroys the active decoder before instantiating the next one, and entering Web Manager stops playback completely to free heap for the Wi-Fi/lwIP stack and avoid concurrent SD access.
- **MP3 sliding window:** `Mp3Decoder` reads into an 8 KB heap buffer and refills whenever unread data drops below 4 KB (larger than the 2308 B max free-format MP3 frame), keeping `memmove` compaction down to roughly once per 10 frames. Supports ID3v2 header skipping and Xing/Info VBR duration parsing.
- **Q15 volume scaling:** Volume is stored in `std::atomic<int32_t>` (unity = `32768`) and applied via `(sample * gain + 16384) >> 15`. At 100% volume the scaling loop is bypassed.
- **Display sleep/wake:** `ActivityGate` turns off the backlight after 60 s of inactivity using lock-free atomics and injected callbacks. When the screen is dark, the first encoder tick or button press (along with its trailing `LONG_PRESS` / `RELEASED` events) only wakes the screen and is swallowed before reaching LVGL.

## Hardware Setup (Prototype)

Pin assignments are centralized in `components/global_config/include/app_config.h`. Display initialization is decoupled through `esp_lcd` and `esp_lvgl_port` — the current breadboard prototype uses a 240x240 `GC9A01` SPI panel, which can be swapped for another `esp_lcd`-compatible screen without changing UI logic.

| Peripheral | Bus / Driver | ESP32 GPIO | Configuration |
| :--- | :--- | :--- | :--- |
| Display (GC9A01) | `SPI3_HOST` | CLK 18, MOSI 23, DC 13, RST 21, CS 5, BL 4 | 10 MHz SPI, DMA enabled, 40-line LVGL draw buffer |
| microSD Card | `SPI2_HOST` | CLK 25, MOSI 33, MISO 32, CS 26 | 8 MHz SPI, FATFS at `/sdcard`, CMD59 bypass hook |
| External DAC | `I2S` (Master) | BCK 14, LRCK 15, DIN 2 | 16-bit stereo Philips I2S, 8x1023 DMA frames |
| Rotary Encoder | `PCNT` | Phase A 19, Phase B 22 | Internal pull-ups, 1000 ns glitch filter, 2 counts/detent |
| Push Buttons | `GPIO` | SELECT 27, PLAY/PAUSE 17, BACK 16 | Active-low with internal pull-ups |

## Web Manager (SoftAP)

Selecting **Web Manager** starts a Wi-Fi AP (`SSID: MUSIC-PLAYER`) with a random 8-digit WPA2-PSK password (`esp_random()`), displays a connection QR code on screen, and serves a single-page interface (`index.html`) at `http://192.168.4.1`.

| Method | Endpoint | Description |
| :--- | :--- | :--- |
| `GET` | `/` | Serves the embedded HTML/JS media manager UI. |
| `GET` | `/api/files` | Streams the SD card playlist/track tree as chunked JSON without buffering the whole library in RAM. |
| `POST` | `/api/upload` | Streams uploaded audio payloads directly to SD in 4 KB chunks (`X-Playlist`, `X-Track` headers). |
| `POST` | `/api/mkdir` | Creates a new playlist directory (`{"playlist": "..."}`). |
| `DELETE` | `/api/file` | Deletes a single track (`{"playlist": "...", "file": "..."}`). |
| `DELETE` | `/api/playlist` | Deletes a playlist folder and all tracks inside (`{"playlist": "..."}`). |

## Repository Structure

- `main/` — hardware initialization, `ActivityGate` wiring, task startup
- `components/player_core/` — `PlaybackEngine` (Core 1), `Player` UI controller (Core 0), UTF-8 LVGL font
- `components/audio_decoders/` — `IAudioDecoder`, `DecoderFactory`, WAV/MP3/OGG decoders, RAII `FilePtr`
- `components/audio_output/` — I2S driver setup, sample-rate reconfiguration, DMA flush
- `components/input_manager/` & `components/hw_button/` — non-blocking debouncer, polling task, `ActivityGate`
- `components/encoder/` — quadrature `PCNT` wrapper and LVGL `indev` callback
- `components/display/` & `components/sd_card/` — SPI3 LCD/LVGL setup, SPI2 FATFS mounting
- `components/media_manager/` & `components/web_server/` — SD directory traversal, chunked JSON streaming, SoftAP HTTP/DNS server
- `components/third_party_codecs/` — `minimp3` and `stb_vorbis`

## Build & Flash

Tested with **ESP-IDF v5.x** (CMake >= 3.16).

```bash
idf.py set-target esp32
idf.py build
idf.py -p <PORT> flash monitor
```