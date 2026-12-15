#include "media_manager.h"

namespace Media {
    bool MediaManager::_is_valid_playlist(const struct dirent* entry) {
        if (entry->d_type == DT_DIR) {
            if (entry->d_name[0] == '.') {
                return false;
            }
            for (size_t i = 0; i < IGNORED_FOLDERS_COUNT; i++) {
                if (strcasecmp(entry->d_name, IGNORED_FOLDERS[i]) == 0) {
                    return false;
                }
            }
            return true;
        }
        return false;
    }

    bool MediaManager::_is_valid_music(const struct dirent* entry) {
        if (entry->d_type == DT_REG || entry->d_type == DT_UNKNOWN) {
            const char* file_ext = strrchr(entry->d_name, '.');
            if (file_ext == nullptr) return false;
            for (size_t i = 0; i < SUPPORTED_AUDIO_EXTENSIONS_COUNT; i++) {
                if (strcasecmp(file_ext, SUPPORTED_AUDIO_EXTENSIONS[i]) == 0) {
                    return true;
                }
            }
        }
        return false;
    }

    size_t MediaManager::get_playlist_count() {
        DIR* main_dir = opendir(_main_path);
        if (main_dir == NULL) {
            return 0;
        }

        struct dirent* entry;

        size_t count = 0;

        while ((entry = readdir(main_dir)) != NULL) {
            if (_is_valid_playlist(entry)) {
                count++;
            }
        }

        closedir(main_dir);
        return count;
    }

    bool MediaManager::get_playlist_name(size_t index, char* out, size_t out_size) {
        if (out == nullptr || out_size == 0) return false;

        DIR* main_dir = opendir(_main_path);
        if (main_dir == NULL) {
            return false;
        }

        struct dirent* entry;

        size_t count = 0;

        while ((entry = readdir(main_dir)) != NULL) {
            if (_is_valid_playlist(entry)) {
                if (count == index) {
                    strlcpy(out, entry->d_name, out_size);
                    closedir(main_dir);
                    return true;
                } else {
                    count++;
                }
            }
        }

        closedir(main_dir);
        return false;
    }

    bool MediaManager::get_track_name(const char* playlist, size_t index, char* str, size_t str_size) {
        if (str == nullptr || str_size == 0 || playlist == nullptr) return false;

        char playlist_path[256];
        snprintf(playlist_path, sizeof(playlist_path), "%s/%s", _main_path, playlist);

        DIR* playlist_dir = opendir(playlist_path);
        if (playlist_dir == NULL) {
            return false;
        }

        struct dirent* entry;
        size_t count = 0;

        while ((entry = readdir(playlist_dir)) != NULL) {
            if (_is_valid_music(entry)) {
                if (count == index) {
                    strlcpy(str, entry->d_name, str_size);
                    closedir(playlist_dir);
                    return true;
                } else {
                    count++;
                }
            }
        }

        closedir(playlist_dir);
        return false;
    }

    bool MediaManager::get_playlists_string(char* out, size_t out_size) {
        if (out == nullptr || out_size == 0) return false;
        out[0] = '\0';

        DIR* main_dir = opendir(_main_path);
        if (main_dir == NULL) {
            return false;
        }

        struct dirent* entry;
        size_t count = 0;

        while ((entry = readdir(main_dir)) != NULL) {
            if (_is_valid_playlist(entry)) {
                if (count > 0) {
                    strlcat(out, "\n", out_size);
                }
                strlcat(out, entry->d_name, out_size);
                count++;
            }
        }

        closedir(main_dir);
        return (count > 0);
    }

    bool MediaManager::get_track_path(const char* playlist, size_t index, char* filePath, size_t out_size) {
        if (filePath == nullptr || out_size == 0 || playlist == nullptr) return false;
        // filePath[0] = '\0';

        char playlist_path[256];
        snprintf(playlist_path, sizeof(playlist_path), "%s/%s", _main_path, playlist);

        DIR* playlist_dir = opendir(playlist_path);
        if (playlist_dir == NULL) {
            return false;
        }

        struct dirent* entry;
        size_t count = 0;

        while ((entry = readdir(playlist_dir)) != NULL) {
            if (_is_valid_music(entry)) {
                if (count == index) {
                    snprintf(filePath, out_size, "%s/%s", playlist_path, entry->d_name);
                    closedir(playlist_dir);
                    return true;
                }
                count++;
            }
        }

        closedir(playlist_dir);
        return false;
    }

    bool MediaManager::get_track_string(const char* playlist, char* out, size_t out_size) {
        if (out == nullptr || out_size == 0 || playlist == nullptr) return false;
        out[0] = '\0';

        char playlist_path[256];
        snprintf(playlist_path, sizeof(playlist_path), "%s/%s", _main_path, playlist);

        DIR* playlist__dir = opendir(playlist_path);
        if (playlist__dir == NULL) {
            return false;
        }

        struct dirent* entry;
        size_t count = 0;

        while ((entry = readdir(playlist__dir)) != NULL) {
            if (_is_valid_music(entry)) {
                if (count > 0) {
                    strlcat(out, "\n", out_size);
                }
                strlcat(out, entry->d_name, out_size);
                count++;
            }
        }

        closedir(playlist__dir);
        return (count > 0);
    }

    bool Media::MediaManager::stream_library_json(chunk_callback_t callback, void* ctx) {
        if (!callback) return false;

        DIR* main_dir = opendir(_main_path);
        if (!main_dir) return false;

        callback("[", 1, ctx);

        struct dirent* p_entry;

        char chunk[256];
        bool first_playlist = true;

        while ((p_entry = readdir(main_dir)) != NULL) {
            if (_is_valid_playlist(p_entry)) {
                if (!first_playlist) callback(",", 1, ctx);
                first_playlist = false;

                int len = sniprintf(chunk, sizeof(chunk), "{\"playlist\":\"%s\",\"tracks\":[", p_entry->d_name);
                callback(chunk, len, ctx);

                char p_path[256];
                sniprintf(p_path, sizeof(p_path), "%s/%s", _main_path, p_entry->d_name);

                DIR* p_dir = opendir(p_path);
                if (p_dir) {
                    bool first_track = true;
                    struct dirent* t_entry;

                    while ((t_entry = readdir(p_dir)) != NULL) {
                        if (_is_valid_music(t_entry)) {
                            if (!first_track) callback(",", 1, ctx);
                            first_track = false;

                            len = sniprintf(chunk, sizeof(chunk), "\"%s\"", t_entry->d_name);
                            callback(chunk, len, ctx);
                        }
                    }
                    closedir(p_dir);
                }
                callback("]}", 2, ctx);
            }
        }
        closedir(main_dir);
        callback("]", 1, ctx);
        return true;
    }

    bool Media::MediaManager::create_playlist(const char* name) {
        if (!name || !*name) return false;

        char path[256];
        int written = sniprintf(path, sizeof(path), "%s/%s", _main_path, name);

        if (written < 0 || static_cast<size_t>(written) >= sizeof(path)) return false;

        return mkdir(path, 0777) == 0;
    }

    bool Media::MediaManager::delete_playlist(const char* name) {
        if (!name || !*name) return false;

        DIR* main_dir = opendir(_main_path);
        if (!main_dir) return false;

        struct dirent* p_entry;
        bool deleted = false;

        while ((p_entry = readdir(main_dir)) != NULL) {
            if (_is_valid_playlist(p_entry) && strcasecmp(p_entry->d_name, name) == 0) {

                char p_path[512];
                int p_len = sniprintf(p_path, sizeof(p_path), "%s/%s", _main_path, p_entry->d_name);

                if (p_len < 0 || p_len >= sizeof(p_path)) break;

                DIR* p_dir = opendir(p_path);
                if (p_dir) {
                    struct dirent* t_entry;
                    while ((t_entry = readdir(p_dir)) != NULL) {
                        if (t_entry->d_name[0] == '.') {
                            if (t_entry->d_name[1] == '\0') continue;
                            if (t_entry->d_name[1] == '.' && t_entry->d_name[2] == '\0') continue;
                        }

                        sniprintf(p_path + p_len, sizeof(p_path) - p_len, "/%s", t_entry->d_name);
                        remove(p_path);
                    }
                    closedir(p_dir);

                    p_path[p_len] = '\0';

                    deleted = (remove(p_path) == 0);
                }
                break;
            }
        }
        closedir(main_dir);
        return deleted;
    }

    bool Media::MediaManager::delete_track(const char* playlist, const char* track) {
        if (!playlist || !*playlist || !track || !*track) return false;

        if (strchr(playlist, '/') || strchr(track, '/') || strchr(playlist, '\\') || strchr(track, '\\') ||
            strstr(playlist, "..") || strstr(track, "..")) {
            return false;
        }

        char t_path[512];
        int t_len = sniprintf(t_path, sizeof(t_path), "%s/%s/%s", _main_path, playlist, track);
        if (t_len < 0 || t_len >= sizeof(t_path)) return false;

        return (remove(t_path) == 0);
    }

}  // namespace Media