function(_mtt_target_links target _linked)
    get_property(cached TARGET ${target} PROPERTY mtt-links SET)
    if(cached)
        get_target_property(found ${target} mtt-links)
        set(${_linked} "${found}" PARENT_SCOPE)
        return()
    endif()

    set(result)
    get_target_property(type ${target} TYPE)
    if(NOT type STREQUAL "INTERFACE_LIBRARY")
        get_target_property(libs ${target} LINK_LIBRARIES)
        if(libs)
            list(APPEND result ${libs})
        endif()
    endif()
    get_target_property(libs ${target} INTERFACE_LINK_LIBRARIES)
    if(libs)
        list(APPEND result ${libs})
    endif()

    set(found)
    foreach(lib IN LISTS result)
        string(REGEX REPLACE "^\\$<LINK_ONLY:([^>]+)>$" "\\1" item "${lib}")
        if(NOT TARGET ${item})
            continue()
        endif()
        get_target_property(aliased ${item} ALIASED_TARGET)
        if(aliased)
            set(item ${aliased})
        endif()
        if(item IN_LIST found)
            continue()
        endif()
        list(APPEND found ${item})
        _mtt_target_links(${item} sub)
        if(sub)
            list(APPEND found ${sub})
        endif()
    endforeach()

    list(REMOVE_DUPLICATES found)
    set_property(TARGET ${target} PROPERTY mtt-links "${found}")
    set(${_linked} "${found}" PARENT_SCOPE)
endfunction()

function(mtt_compile target)
    if(NOT MTT_CORE_GPU OR NOT TARGET ${target})
        return()
    endif()
    get_target_property(aliased ${target} ALIASED_TARGET)
    if(aliased)
        set(target ${aliased})
    endif()
    get_target_property(type ${target} TYPE)
    get_property(compiled TARGET ${target} PROPERTY mtt-compiled SET)
    if(compiled OR type STREQUAL "INTERFACE_LIBRARY")
        return()
    endif()

    set(linked)
    _mtt_target_links(${target} linked)
    if(NOT ("mtt-core" IN_LIST linked OR "mtt::core" IN_LIST linked))
        return()
    endif()
    set_property(TARGET ${target} PROPERTY mtt-compiled TRUE)

    set(interface ${target}-interface)
    add_library(${interface} INTERFACE)
    foreach(prop INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES)
        get_target_property(inc ${target} ${prop})
        if(inc)
            target_include_directories(${interface} INTERFACE ${inc})
        endif()
    endforeach()
    foreach(prop COMPILE_DEFINITIONS INTERFACE_COMPILE_DEFINITIONS)
        get_target_property(def ${target} ${prop})
        if(def)
            target_compile_definitions(${interface} INTERFACE ${def})
        endif()
    endforeach()

    set(bcs)
    foreach(dep IN LISTS linked)
        get_target_property(defs ${dep} INTERFACE_COMPILE_DEFINITIONS)
        if(defs)
            target_compile_definitions(${interface} INTERFACE ${defs})
        endif()
        get_target_property(imported ${dep} IMPORTED)
        if((dep STREQUAL "mtt-core" OR dep STREQUAL "mtt::core") AND imported)
            target_include_directories(${interface} BEFORE INTERFACE ${MTT_DEVICE_INCLUDES})
        elseif(dep STREQUAL "mtt-core" OR dep STREQUAL "mtt::core")
            get_target_property(path ${dep} mtt-path)
            target_include_directories(${interface} BEFORE INTERFACE "${path}/src-device" "${path}/src")
        else()
            get_target_property(included ${dep} INTERFACE_INCLUDE_DIRECTORIES)
            if(included)
                target_include_directories(${interface} INTERFACE ${included})
            endif()
            get_target_property(included ${dep} INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
            if(included)
                target_include_directories(${interface} SYSTEM INTERFACE ${included})
            endif()

            if(imported)
                get_target_property(bc ${dep} MTT_BITCODE)
            else()
                mtt_compile(${dep})
                get_target_property(bc ${dep} mtt-bitcode)
            endif()
            if(bc)
                list(APPEND bcs ${dep})
            endif()
        endif()
    endforeach()

    get_target_property(srcs ${target} SOURCES)
    get_target_property(src_dir ${target} SOURCE_DIR)
    set(bc_dir ${CMAKE_CURRENT_BINARY_DIR}/bc/${target})
    file(MAKE_DIRECTORY ${bc_dir})

    target_compile_options(${target} PRIVATE
        $<$<CXX_COMPILER_ID:Clang,AppleClang,GNU>:-fmacro-prefix-map=${CMAKE_SOURCE_DIR}=${target}>
    )

    set(cxx_std "${CMAKE_CXX_STANDARD}")
    if(NOT cxx_std)
        set(cxx_std 26)
    endif()
    set(compile_flags
        -std=c++${cxx_std}
        -fmacro-prefix-map=${CMAKE_SOURCE_DIR}=${target}
    )
    if(APPLE AND CMAKE_OSX_SYSROOT)
        list(APPEND compile_flags -isysroot ${CMAKE_OSX_SYSROOT})
    endif()
    if(APPLE AND CMAKE_OSX_DEPLOYMENT_TARGET)
        list(APPEND compile_flags -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET})
    endif()

    set(inc_expr "$<REMOVE_DUPLICATES:$<FILTER:$<TARGET_PROPERTY:${interface},INTERFACE_INCLUDE_DIRECTORIES>,EXCLUDE,^$>>")
    set(def_expr "$<REMOVE_DUPLICATES:$<FILTER:$<TARGET_PROPERTY:${interface},INTERFACE_COMPILE_DEFINITIONS>,EXCLUDE,^$>>")

    set(objs)
    foreach(src IN LISTS srcs)
        if(NOT src MATCHES "\\.cpp$")
            continue()
        endif()
        if(NOT IS_ABSOLUTE "${src}")
            set(src "${src_dir}/${src}")
        endif()
        string(MD5 hash "${src}")
        get_filename_component(name "${src}" NAME)
        set(bc "${bc_dir}/${hash}_${name}.bc")
        set(dep "${bc_dir}/${hash}_${name}.d")

        add_custom_command(
            OUTPUT "${bc}"
            COMMAND mtt::compiler compile
                ${compile_flags}
                "$<$<BOOL:${inc_expr}>:-I$<JOIN:${inc_expr},;-I>>"
                "$<$<BOOL:${def_expr}>:-D$<JOIN:${def_expr},;-D>>"
                -MD -MF "${dep}"
                -c "${src}" -o "${bc}"
            DEPENDS "${src}"
            DEPFILE "${dep}"
            COMMAND_EXPAND_LISTS
            COMMENT "Compiling device bitcode ${name}"
            VERBATIM
        )
        list(APPEND objs "${bc}")
    endforeach()

    if(type STREQUAL "EXECUTABLE")
        set(link_inputs ${objs})
        set(link_deps ${objs})
        foreach(dep IN LISTS bcs)
            get_target_property(imported ${dep} IMPORTED)
            if(imported)
                get_target_property(bc ${dep} MTT_BITCODE)
                set(bc "$<TARGET_LINKER_FILE_DIR:${dep}>/${bc}")
            else()
                get_target_property(bc ${dep} mtt-bitcode)
                list(APPEND link_deps ${dep}-bc)
            endif()
            list(APPEND link_inputs ${bc})
            list(APPEND link_deps ${bc})
        endforeach()
        if(NOT link_inputs)
            return()
        endif()

        set(pack "${bc_dir}/${target}.mtt")
        set(embed "${bc_dir}/${target}.mtt.cpp")
        add_custom_command(
            OUTPUT "${pack}" "${embed}"
            COMMAND mtt::compiler link
                ${link_inputs}
                -o "${pack}"
                -e "${embed}"
            DEPENDS ${link_deps}
            COMMENT "Linking device shaders ${target}"
            VERBATIM
        )
        set_source_files_properties("${embed}" PROPERTIES
            GENERATED TRUE
            OBJECT_DEPENDS "${pack}"
        )
        target_sources(${target} PRIVATE "${embed}")
    else()
        if(NOT objs)
            return()
        endif()
        set(out_dir "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
        if(NOT out_dir)
            set(out_dir "${CMAKE_CURRENT_BINARY_DIR}")
        endif()
        set(out_bc "${out_dir}/${target}.bc")

        add_custom_command(
            OUTPUT "${out_bc}"
            COMMAND mtt::compiler link ${objs} -o "${out_bc}"
            DEPENDS ${objs}
            COMMENT "Linking device bitcode ${target}.bc"
            VERBATIM
        )
        set_target_properties(${target} PROPERTIES
            mtt-bitcode "${out_bc}"
            MTT_BITCODE "${target}.bc"
        )
        set_property(TARGET ${target} APPEND PROPERTY EXPORT_PROPERTIES MTT_BITCODE)
        add_custom_target(${target}-bc ALL DEPENDS "${out_bc}")
    endif()
endfunction()
