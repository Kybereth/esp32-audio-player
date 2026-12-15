idf_component_register(
	SRCS "src/wav_decoder.cpp" "src/decoder_factory.cpp" "src/mp3_decoder.cpp" "src/ogg_decoder.cpp"
	INCLUDE_DIRS "include"
	REQUIRES global_config
    PRIV_REQUIRES vfs third_party_codecs
)
