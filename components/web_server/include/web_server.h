#pragma once

#include "app_config.h"
#include "cJSON.h"
#include "esp_err.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "media_manager.h"
#include <stdint.h>

class WebServer {
public:
    explicit WebServer(Media::MediaManager& media) : _media(&media) {};
    ~WebServer();

    esp_err_t init_softap();
    esp_err_t start(const char* password);
    esp_err_t stop();

private:
    inline void _create_handlers();
    httpd_handle_t _server{nullptr};
    Media::MediaManager* _media;

    int _dns_socket{-1};
    TaskHandle_t _dns_task_handle{nullptr};
    static void _dns_server_task(void* arg);
};