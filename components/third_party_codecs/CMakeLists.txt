idf_component_register(
	SRCS "src/stb_vorbis_impl.c" "src/minimp3_impl.c"
	INCLUDE_DIRS "include"
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    "-Wno-error"
    "-Wno-unused-variable"
    "-Wno-unused-function"
    "-Wno-sign-compare"

)
