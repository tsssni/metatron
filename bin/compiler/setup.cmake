list(APPEND deps clang llvm magic-enum)
if(MTTR_COMPILER_VULKAN)
    list(APPEND deps spirv-headers spirv-tools)
endif()
