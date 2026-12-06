list(APPEND deps glaze cpptrace)
if(MTT_CORE_CPU)
    list(APPEND deps astcenc bcdec)
endif()
