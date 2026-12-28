list(APPEND deps glaze cpptrace)
if(MTTR_CORE_CPU)
    list(APPEND deps astcenc bcdec)
endif()
