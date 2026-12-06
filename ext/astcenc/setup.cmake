find_path(ASTCENC_INCLUDE_DIR astcenc.h REQUIRED)
find_library(
    ASTCENC_LIBRARY
    NAMES
        astcenc
        astcenc-avx2-shared
        astcenc-sse4.1-shared
        astcenc-sse2-shared
        astcenc-neon-shared
        astcenc-none-shared
        astcenc-avx2-static
        astcenc-sse4.1-static
        astcenc-sse2-static
        astcenc-neon-static
        astcenc-none-static
    REQUIRED
)
target_include_directories(${target} INTERFACE ${ASTCENC_INCLUDE_DIR})
list(APPEND deps ${ASTCENC_LIBRARY})
