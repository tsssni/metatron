extend(Clang)
target_include_directories(${target} SYSTEM INTERFACE ${CLANG_INCLUDE_DIRS})
list(APPEND deps clang-cpp)
