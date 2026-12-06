find_path(BCDEC_INCLUDE_DIR bcdec.h REQUIRED)
target_include_directories(${target} INTERFACE ${BCDEC_INCLUDE_DIR})
