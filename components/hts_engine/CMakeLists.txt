idf_component_register(
    SRCS
        "lib/HTS_audio.c"
        "lib/HTS_engine.c"
        "lib/HTS_gstream.c"
        "lib/HTS_label.c"
        "lib/HTS_misc.c"
        "lib/HTS_model.c"
        "lib/HTS_pstream.c"
        "lib/HTS_sstream.c"
        "lib/HTS_vocoder.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "lib"
)
# HTS_EMBEDDED: upstream's official embedded mode (M-sequence noise + 4th-order Pade).
# About 25% faster than the standard mode, with a 0.09 dB spectrum difference (measured on the host).
target_compile_definitions(${COMPONENT_LIB} PRIVATE AUDIO_PLAY_NONE HTS_EMBEDDED)
# Vendored C sources: silence warnings that come from upstream (keep our edits minimal).
# The vocoder is dominated by per-sample float math, so -Ofast (it does not handle NaN/Inf).
target_compile_options(${COMPONENT_LIB} PRIVATE
    -Wno-error=maybe-uninitialized -Wno-unused-but-set-variable
    -Ofast -fno-strict-aliasing)
