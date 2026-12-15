idf_component_register(
	SRCS "main.cpp"
	INCLUDE_DIRS "."
	PRIV_REQUIRES web_server player_core input_manager audio_output sd_card display encoder hw_button audio_decoders media_manager)