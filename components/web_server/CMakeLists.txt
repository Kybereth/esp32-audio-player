idf_component_register(
    SRCS "web_server.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_http_server esp_wifi json media_manager global_config
    EMBED_FILES "index.html"
)