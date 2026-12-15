idf_component_register(
	SRCS "audio_output.cpp"
	INCLUDE_DIRS "include"
	REQUIRES driver esp_driver_i2s global_config
	PRIV_REQUIRES audio_decoders
)
