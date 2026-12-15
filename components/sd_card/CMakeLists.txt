idf_component_register(SRCS "sd_card.cpp"
	INCLUDE_DIRS "include"
	REQUIRES fatfs sdmmc global_config esp_driver_sdmmc media_manager)
