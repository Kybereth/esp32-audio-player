#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace Core {

    // Commands accepted by the playback engine.
    enum class PlayerCmd : uint8_t { NEXT, PREV, TOGGLE_PAUSE, PLAY_INDEX, SEEK, STOP };

    // Engine state. Only the engine task ever writes it; everyone else sees it via PlayerStatus.
    enum class PlayerState : uint8_t { PAUSED, PLAYING, STOPPED, ERROR };

    // Why the last command could not be honoured (cleared by the next successful one).
    enum class PlayerError : uint8_t { NONE, NO_SUCH_TRACK, OPEN_FAILED, NOTHING_PLAYABLE };

    // User-interface events posted by the input layer; consumed inside the LVGL task.
    enum class UiEvent : uint8_t { SELECT, PLAY_PAUSE, BACK };

    inline constexpr size_t kNameMax = 128;  // playlist folder name, UTF-8 bytes incl. NUL
    inline constexpr size_t kTitleMax = 96;  // track title shown on screen
    inline constexpr size_t kPathMax = 256;  // full track path

    // Command message. Plain old data: copied by value through a FreeRTOS queue.
    struct PlayerMessage {
        PlayerCmd cmd{PlayerCmd::STOP};
        uint32_t track_index{0};    // PLAY_INDEX
        uint32_t seek_sec{0};       // SEEK
        char playlist[kNameMax]{};  // PLAY_INDEX
    };

    // Immutable snapshot of the engine, copied by value through a length-1 mailbox.
    // Consumers never hold a pointer into the engine, so there is no lifetime to race on.
    struct PlayerStatus {
        PlayerState state{PlayerState::STOPPED};
        PlayerError error{PlayerError::NONE};
        uint32_t pos_sec{0};
        uint32_t total_sec{0};    // 0 == unknown duration (not seekable)
        uint32_t track_index{0};  // index inside the current playlist
        uint32_t track_seq{0};    // +1 on every successful track start -> refresh the title
        uint32_t seek_seq{0};     // +1 for every SEEK command PROCESSED (applied or rejected)
        uint32_t error_seq{0};    // +1 every time a command FAILS, even if playback carries on
        char title[kTitleMax]{};
    };

    static_assert(std::is_trivially_copyable_v<PlayerMessage>, "queued by memcpy");
    static_assert(std::is_trivially_copyable_v<PlayerStatus>, "mailboxed by memcpy");

    // Copies a UTF-8 string into a fixed buffer. Returns true if it fitted completely.
    // On truncation the cut is moved back to a character boundary, so a multi-byte
    // sequence is never split (a split name makes opendir() fail on multi-byte UTF-8 folder names).
    inline bool copy_name(char* dst, size_t cap, const char* src) {
        if (!dst || cap == 0) return false;
        if (!src) {
            dst[0] = '\0';
            return true;
        }
        const size_t len = std::strlen(src);
        if (len < cap) {
            std::memcpy(dst, src, len + 1);
            return true;
        }
        size_t n = cap - 1;
        while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80)
            --n;
        std::memcpy(dst, src, n);
        dst[n] = '\0';
        return false;
    }

}  // namespace Core
