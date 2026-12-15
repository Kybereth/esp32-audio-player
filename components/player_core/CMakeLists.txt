idf_component_register(
    SRCS "player_core.cpp" "playback_engine.cpp" "roboto_condensed_14.c"
    INCLUDE_DIRS "include"
    REQUIRES sd_card audio_output web_server lvgl audio_decoders media_manager 
)