list(APPEND deps glaze cpptrace vulkan)
if(MTTR_CORE_METAL)
    list(APPEND deps metal)
endif()
