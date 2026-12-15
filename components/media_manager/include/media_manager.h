#pragma once
#include <dirent.h>
#include <memory>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

namespace Media {
    inline static constexpr const char* SUPPORTED_AUDIO_EXTENSIONS[] = {".wav", ".mp3", ".ogg"};
    inline constexpr size_t SUPPORTED_AUDIO_EXTENSIONS_COUNT =
        sizeof(SUPPORTED_AUDIO_EXTENSIONS) / sizeof(SUPPORTED_AUDIO_EXTENSIONS[0]);

    inline static constexpr const char* IGNORED_FOLDERS[] = {"Android", "LOST.DIR", "System Volume Information",
                                                             "$RECYCLE.BIN"};
    inline constexpr size_t IGNORED_FOLDERS_COUNT = sizeof(IGNORED_FOLDERS) / sizeof(IGNORED_FOLDERS[0]);

    typedef void (*chunk_callback_t)(const char* chunk, size_t length, void* ctx);

    class MediaManager {
    private:
        const char* _main_path = "/sdcard";
        const int WRITE_BUF_SIZE = 4096;

        bool _is_valid_playlist(const struct dirent* entry);
        bool _is_valid_music(const struct dirent* entry);

    public:
        size_t get_playlist_count();
        bool get_playlist_name(size_t index, char* out, size_t out_size);
        bool get_playlists_string(char* out, size_t out_size);
        bool get_track_path(const char* playlist, size_t index, char* filePath, size_t out_size);
        bool get_track_name(const char* playlist, size_t index, char* str, size_t str_size);

        bool get_track_string(const char* playlist, char* out, size_t out_size);

        bool stream_library_json(chunk_callback_t callback, void* ctx);

        bool create_playlist(const char* name);
        bool delete_playlist(const char* name);
        bool delete_track(const char* playlist, const char* track);

        template <typename ReadFunc>
        bool write_track(const char* playlist, const char* track, size_t size, ReadFunc reader);
    };

    template <typename ReadFunc>
    bool Media::MediaManager::write_track(const char* playlist, const char* track, size_t size, ReadFunc reader) {
        if (!playlist || !*playlist || !track || !*track) return false;

        if (strchr(playlist, '/') || strchr(track, '/') || strchr(playlist, '\\') || strchr(track, '\\') ||
            strstr(playlist, "..") || strstr(track, "..")) {
            return false;
        }

        char path[512];
        int path_len = sniprintf(path, sizeof(path), "%s/%s/%s", _main_path, playlist, track);
        if (path_len < 0 || path_len >= sizeof(path)) return false;

        FILE* file = fopen(path, "wb");
        if (!file) {
            return false;
        }

        auto buf = std::make_unique<char[]>(WRITE_BUF_SIZE);
        size_t count = 0;
        while (count < size) {
            size_t remaining = size - count;
            size_t to_read = (remaining < WRITE_BUF_SIZE) ? remaining : WRITE_BUF_SIZE;

            int ret = reader(buf.get(), to_read);
            if (ret <= 0) {
                fclose(file);
                remove(path);
                return false;
            }

            size_t written = fwrite(buf.get(), 1, ret, file);
            count += written;

            if (written < (size_t)ret) {

                fclose(file);
                remove(path);
                return false;
            }
        }

        fclose(file);
        return (count == size);
    }
}  // namespace Media