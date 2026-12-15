#include "web_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

static constexpr size_t MAX_JSON_PAYLOAD = 384;

static const char* TAG = "WebServer";
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");

static esp_err_t upload_handler(httpd_req_t* req);
static esp_err_t get_files_handler(httpd_req_t* req);
static esp_err_t mkdir_handler(httpd_req_t* req);
static esp_err_t delete_file_handler(httpd_req_t* req);
static esp_err_t delete_playlist_handler(httpd_req_t* req);
static void send_chunk_callback(const char* chunk, size_t lenght, void* ctx);

esp_err_t index_get_handler(httpd_req_t* req) {
    const uint32_t html_size = index_html_end - index_html_start;
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, (const char*)index_html_start, html_size);
    return ESP_OK;
}

static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "Device connected to AP");
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        ESP_LOGI(TAG, "Device disconnected from AP");
    }
}

esp_err_t captive_portal_404_handler(httpd_req_t* req, httpd_err_code_t err) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

void WebServer::_dns_server_task(void* arg) {
    WebServer* self = static_cast<WebServer*>(arg);

    struct sockaddr_in server_addr = {};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(53);
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    self->_dns_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (self->_dns_socket < 0) {
        vTaskDelete(NULL);
        return;
    }

    bind(self->_dns_socket, (struct sockaddr*)&server_addr, sizeof(server_addr));

    uint8_t rx_buffer[128];
    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);

    while (1) {
        int len =
            recvfrom(self->_dns_socket, rx_buffer, sizeof(rx_buffer), 0, (struct sockaddr*)&client_addr, &addr_len);

        if (len <= 0) break;

        rx_buffer[2] |= 0x80;
        rx_buffer[3] |= 0x80;
        rx_buffer[6] = 0x00;
        rx_buffer[7] = 0x01;

        const uint8_t dns_answer[] = {0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00,
                                      0x00, 0x3C, 0x00, 0x04, 192,  168,  4,    1};

        if (len + sizeof(dns_answer) <= sizeof(rx_buffer)) {
            memcpy(rx_buffer + len, dns_answer, sizeof(dns_answer));
            sendto(self->_dns_socket, rx_buffer, len + sizeof(dns_answer), 0, (struct sockaddr*)&client_addr, addr_len);
        }
    }

    if (self->_dns_socket != -1) {
        close(self->_dns_socket);
        self->_dns_socket = -1;
    }

    self->_dns_task_handle = nullptr;
    vTaskDelete(NULL);
}

void urldecode(const char* src, char* dst) {
    char a, b;
    while (*src) {
        if ((*src == '%') && (a = src[1]) && (b = src[2]) && isxdigit(a) && isxdigit(b)) {
            if (a >= 'a') a &= ~(1 << 5);
            if (a >= 'A')
                a = a - 'A' + 10;
            else
                a -= '0';

            if (b >= 'a') b &= ~(1 << 5);
            if (b >= 'A')
                b = b - 'A' + 10;
            else
                b -= '0';

            *dst++ = (char)(16 * a + b);
            src += 3;

        } else if (*src == '+') {
            *dst++ = ' ';
            src++;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

esp_err_t WebServer::init_softap() {
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = false;

    esp_wifi_init(&cfg);

    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL);

    return ESP_OK;
}

inline void WebServer::_create_handlers() {

    httpd_uri_t handlers[]{
        {.uri = "/", .method = HTTP_GET, .handler = index_get_handler, .user_ctx = nullptr},
        {.uri = "/api/upload", .method = HTTP_POST, .handler = upload_handler, .user_ctx = this->_media},
        {.uri = "/api/files", .method = HTTP_GET, .handler = get_files_handler, .user_ctx = this->_media},
        {.uri = "/api/mkdir", .method = HTTP_POST, .handler = mkdir_handler, .user_ctx = this->_media},
        {.uri = "/api/file", .method = HTTP_DELETE, .handler = delete_file_handler, .user_ctx = this->_media},
        {.uri = "/api/playlist", .method = HTTP_DELETE, .handler = delete_playlist_handler, .user_ctx = this->_media}};

    size_t handlers_count = sizeof(handlers) / sizeof(handlers[0]);
    for (size_t h = 0; h < handlers_count; h++) {
        if (httpd_register_uri_handler(_server, &handlers[h]) == ESP_OK) {
            ESP_LOGI(TAG, "Handler '%s' has been created.", handlers[h].uri);
        } else {
            ESP_LOGE(TAG, "Can't create handler '%s'", handlers[h].uri);
        }
    }
}

void send_chunk_callback(const char* chunk, size_t lenght, void* ctx) {
    auto* req = static_cast<httpd_req_t*>(ctx);
    httpd_resp_send_chunk(req, chunk, lenght);
}

static esp_err_t get_files_handler(httpd_req_t* req) {
    auto* media = static_cast<Media::MediaManager*>(req->user_ctx);
    if (!media) return ESP_FAIL;

    httpd_resp_set_type(req, "application/json");

    media->stream_library_json(send_chunk_callback, req);

    httpd_resp_send_chunk(req, NULL, 0);

    return ESP_OK;
}

static esp_err_t upload_handler(httpd_req_t* req) {
    auto* media = static_cast<Media::MediaManager*>(req->user_ctx);
    if (!media) return ESP_FAIL;

    if (req->content_len <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid payload size");
        return ESP_FAIL;
    }

    char playlist_buf[256];
    char track_buf[1024];

    int playlist_len = httpd_req_get_hdr_value_len(req, "X-Playlist");
    int track_len = httpd_req_get_hdr_value_len(req, "X-Track");

    if (playlist_len <= 0 || track_len <= 0 || playlist_len >= sizeof(playlist_buf) || track_len >= sizeof(track_buf)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid header length");
        return ESP_FAIL;
    }

    httpd_req_get_hdr_value_str(req, "X-Playlist", playlist_buf, sizeof(playlist_buf));
    httpd_req_get_hdr_value_str(req, "X-Track", track_buf, sizeof(track_buf));

    char decoded_playlist[256];
    char decoded_track[1024];

    urldecode(playlist_buf, decoded_playlist);
    urldecode(track_buf, decoded_track);

    bool res = media->write_track(decoded_playlist, decoded_track, req->content_len, [&req](char* buf, int len) -> int {
        if (!buf) return -1;

        constexpr int MAX_RETRIES = 3;
        for (int i = 0; i < MAX_RETRIES; i++) {
            int ret = httpd_req_recv(req, buf, len);
            if (ret != HTTPD_SOCK_ERR_TIMEOUT) {
                return ret;
            }
        }
        return HTTPD_SOCK_ERR_TIMEOUT;
    });

    if (!res) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Upload failed");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"status\":\"ok\"}", HTTPD_RESP_USE_STRLEN);

    return ESP_OK;
}

static esp_err_t mkdir_handler(httpd_req_t* req) {
    auto* media = static_cast<Media::MediaManager*>(req->user_ctx);
    if (!media) return ESP_FAIL;

    if (req->content_len <= 0 || req->content_len > MAX_JSON_PAYLOAD) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid payload size");
        return ESP_FAIL;
    }

    char buf[MAX_JSON_PAYLOAD + 1];
    int ret = httpd_req_recv(req, buf, req->content_len);

    if (ret <= 0) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Receive error");
        return ESP_FAIL;
    }
    buf[ret] = '\0';

    cJSON* json = cJSON_Parse(buf);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    const cJSON* playlist_val = cJSON_GetObjectItemCaseSensitive(json, "playlist");
    if (!cJSON_IsString(playlist_val) || !playlist_val->valuestring) {
        cJSON_Delete(json);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing 'playlist' string");
        return ESP_FAIL;
    }

    bool created = media->create_playlist(playlist_val->valuestring);
    cJSON_Delete(json);
    if (!created) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "FS error");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"status\":\"ok\"}", HTTPD_RESP_USE_STRLEN);

    return ESP_OK;
}

static esp_err_t delete_file_handler(httpd_req_t* req) {
    auto* media = static_cast<Media::MediaManager*>(req->user_ctx);
    if (!media) return ESP_FAIL;

    if (req->content_len <= 0 || req->content_len > MAX_JSON_PAYLOAD) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid payload size");
        return ESP_FAIL;
    }

    char buf[MAX_JSON_PAYLOAD + 1];
    int ret = httpd_req_recv(req, buf, req->content_len);

    if (ret <= 0) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Receive error");
        return ESP_FAIL;
    }
    buf[ret] = '\0';

    cJSON* json = cJSON_Parse(buf);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    const cJSON* playlist_val = cJSON_GetObjectItemCaseSensitive(json, "playlist");
    const cJSON* file_val = cJSON_GetObjectItemCaseSensitive(json, "file");
    if (!cJSON_IsString(playlist_val) || !playlist_val->valuestring || !cJSON_IsString(file_val) ||
        !file_val->valuestring) {
        cJSON_Delete(json);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing 'playlist' or 'file' string");
        return ESP_FAIL;
    }

    bool deleted = media->delete_track(playlist_val->valuestring, file_val->valuestring);
    cJSON_Delete(json);
    if (!deleted) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "FS error");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"status\":\"ok\"}", HTTPD_RESP_USE_STRLEN);

    return ESP_OK;
}

static esp_err_t delete_playlist_handler(httpd_req_t* req) {
    auto* media = static_cast<Media::MediaManager*>(req->user_ctx);
    if (!media) return ESP_FAIL;

    if (req->content_len <= 0 || req->content_len > MAX_JSON_PAYLOAD) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid payload size");
        return ESP_FAIL;
    }

    char buf[MAX_JSON_PAYLOAD + 1];
    int ret = httpd_req_recv(req, buf, req->content_len);

    if (ret <= 0) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Receive error");
        return ESP_FAIL;
    }
    buf[ret] = '\0';

    cJSON* json = cJSON_Parse(buf);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    const cJSON* playlist_val = cJSON_GetObjectItemCaseSensitive(json, "playlist");
    if (!cJSON_IsString(playlist_val) || !playlist_val->valuestring) {
        cJSON_Delete(json);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing 'playlist' string");
        return ESP_FAIL;
    }

    bool deleted = media->delete_playlist(playlist_val->valuestring);
    cJSON_Delete(json);
    if (!deleted) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "FS error");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"status\":\"ok\"}", HTTPD_RESP_USE_STRLEN);

    return ESP_OK;
}

esp_err_t WebServer::start(const char* password) {
    if (_server != nullptr) return ESP_OK;

    wifi_config_t wifi_config = {};
    size_t ssid_len = strlen(WIFI_SSID);
    if (ssid_len > sizeof(wifi_config.ap.ssid)) {
        ssid_len = sizeof(wifi_config.ap.ssid);
    }
    memcpy(wifi_config.ap.ssid, WIFI_SSID, ssid_len);
    wifi_config.ap.ssid_len = ssid_len;
    wifi_config.ap.channel = 1;
    wifi_config.ap.max_connection = 1;
    wifi_config.ap.pmf_cfg.required = false;

    if (password != nullptr) {
        size_t password_len = strlen(password);

        if (password_len > sizeof(wifi_config.ap.password)) {
            return ESP_ERR_INVALID_ARG;
        }

        memcpy(wifi_config.ap.password, password, password_len);
        wifi_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        wifi_config.ap.authmode = WIFI_AUTH_OPEN;
    }

    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &wifi_config);

    ESP_LOGI(TAG, "wifi_init_softap finished. SSID:%s password:%s", WIFI_SSID, password ? password : "none");

    esp_wifi_start();

    httpd_config_t conf = HTTPD_DEFAULT_CONFIG();
    conf.stack_size = 8192;
    conf.lru_purge_enable = true;

    esp_err_t ret = httpd_start(&_server, &conf);
    if (ret == ESP_OK) {
        _create_handlers();

        httpd_register_err_handler(_server, HTTPD_404_NOT_FOUND, captive_portal_404_handler);
        xTaskCreate(_dns_server_task, "dns_task", 2048, this, 5, &_dns_task_handle);
    }

    return ret;
}

esp_err_t WebServer::stop() {
    if (_dns_socket != -1) {
        close(_dns_socket);
        _dns_socket = -1;
    }

    if (_server) {
        httpd_stop(_server);
        _server = nullptr;
    }
    esp_wifi_stop();
    return ESP_OK;
}

WebServer::~WebServer() { stop(); }
