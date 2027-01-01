function(_mttr_target_links target _linked)
    get_property(cached TARGET ${target} PROPERTY mttr-links SET)
    if(cached)
        get_target_property(found ${target} mttr-links)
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
        _mttr_target_links(${item} sub)
        if(sub)
            list(APPEND found ${sub})
        endif()
    endforeach()

    list(REMOVE_DUPLICATES found)
    set_property(TARGET ${target} PROPERTY mttr-links "${found}")
    set(${_linked} "${found}" PARENT_SCOPE)
endfunction()

function(mttr_compile target)
    if(NOT MTTR_CORE_GPU OR NOT TARGET ${target})
        return()
    endif()
    get_target_property(aliased ${target} ALIASED_TARGET)
    if(aliased)
        set(target ${aliased})
    endif()
    get_target_property(type ${target} TYPE)
    get_target_property(imported ${target} IMPORTED)
    get_property(compiled TARGET ${target} PROPERTY mttr-compiled SET)
    if(compiled OR imported OR type STREQUAL "INTERFACE_LIBRARY")
        return()
    endif()
    if(type STREQUAL "STATIC_LIBRARY")
        message(FATAL_ERROR "mttr_compile: static library target '${target}' is not supported")
    endif()

    set(linked)
    _mttr_target_links(${target} linked)
    set(scope ${target} ${linked})
    if(NOT ("mttr-core" IN_LIST scope OR "mttr::core" IN_LIST scope))
        return()
    endif()
    set_property(TARGET ${target} PROPERTY mttr-compiled TRUE)

    set(interface ${target}-interface)
    add_library(${interface} INTERFACE)
    set(libs)
    set(deps)

    foreach(dep IN LISTS scope)
        get_target_property(imported ${dep} IMPORTED)
        get_target_property(path ${dep} mttr-path)
        get_target_property(defs ${dep} INTERFACE_COMPILE_DEFINITIONS)
        if(defs)
            target_compile_definitions(${interface} INTERFACE ${defs})
        endif()

        if(dep STREQUAL target)
            get_target_property(defs ${dep} COMPILE_DEFINITIONS)
            if(defs)
                target_compile_definitions(${interface} INTERFACE ${defs})
            endif()
        endif()

        if((dep STREQUAL "mttr-core" OR dep STREQUAL "mttr::core") AND imported)
            target_include_directories(${interface} BEFORE INTERFACE ${MTTR_DEVICE_INCLUDES})
        elseif(dep STREQUAL "mttr-core" OR dep STREQUAL "mttr::core")
            target_include_directories(${interface} BEFORE INTERFACE "${path}/src-device" "${path}/src")
        else()
            get_target_property(included ${dep} INTERFACE_INCLUDE_DIRECTORIES)
            if(included)
                target_include_directories(${interface} INTERFACE ${included})
            endif()

            if(dep STREQUAL target)
                get_target_property(included ${dep} INCLUDE_DIRECTORIES)
                if(included)
                    target_include_directories(${interface} INTERFACE ${included})
                endif()
            endif()

            get_target_property(included ${dep} INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
            if(included)
                target_include_directories(${interface} SYSTEM INTERFACE ${included})
            endif()
        endif()

        if(dep STREQUAL target)
            continue()
        endif()

        if(imported)
            get_target_property(item ${dep} MTTR_LIB)
            if(item)
                list(APPEND libs "$<TARGET_FILE_DIR:${dep}>/${item}")
            endif()
            continue()
        endif()

        mttr_compile(${dep})
        get_target_property(item ${dep} mttr-lib)
        if(NOT item)
            continue()
        endif()

        list(APPEND libs "${item}")
        get_target_property(dir ${dep} BINARY_DIR)
        if(NOT dir STREQUAL CMAKE_CURRENT_BINARY_DIR)
            list(APPEND deps "${dep}")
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

    foreach(dir IN LISTS CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES)
        if(dir MATCHES "/lib/gcc/|/resource-root/")
            continue()
        elseif(dir MATCHES "libSystem|glibc|/usr/include$")
            list(APPEND compile_flags -idirafter "${dir}")
        else()
            list(APPEND compile_flags -isystem "${dir}")
        endif()
    endforeach()

    set(inc_expr "$<REMOVE_DUPLICATES:$<FILTER:$<TARGET_PROPERTY:${interface},INTERFACE_INCLUDE_DIRECTORIES>,EXCLUDE,^$>>")
    set(def_expr "$<REMOVE_DUPLICATES:$<FILTER:$<TARGET_PROPERTY:${interface},INTERFACE_COMPILE_DEFINITIONS>,EXCLUDE,^$>>")

    if(target STREQUAL "mttr-core" OR target STREQUAL "mttr::core")
        get_target_property(path ${target} mttr-path)
        list(FILTER srcs INCLUDE REGEX "^${path}/src/")
    endif()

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
            COMMAND mttr::compiler compile
                ${compile_flags}
                "$<$<BOOL:${inc_expr}>:-I$<JOIN:${inc_expr},;-I>>"
                "$<$<BOOL:${def_expr}>:-D$<JOIN:${def_expr},;-D>>"
                -MD -MF "${dep}"
                -c "${src}" -o "${bc}"
            DEPENDS "${src}" $<TARGET_FILE:mttr::compiler>
            DEPFILE "${dep}"
            COMMAND_EXPAND_LISTS
            COMMENT "Building MTTR object ${name}"
            VERBATIM
        )
        list(APPEND objs "${bc}")
    endforeach()

    if(NOT objs)
        return()
    endif()

    set(pack "${bc_dir}/${target}.mttrbin")
    set(embed "${bc_dir}/${target}.mttrbin.cpp")
    set(outputs "${pack}" "${embed}")
    set(link_flags -o "${pack}" -e "${embed}")
    if(NOT type STREQUAL "EXECUTABLE")
        set(lib "${bc_dir}/${target}.mttrlib")
        list(APPEND outputs "${lib}")
        list(APPEND link_flags -a "${lib}")
        set_property(TARGET ${target} PROPERTY mttr-lib "${lib}")
        set_property(TARGET ${target} PROPERTY MTTR_LIB "${target}.mttrlib")
        set_property(TARGET ${target} APPEND PROPERTY EXPORT_PROPERTIES MTTR_LIB)
    endif()
    foreach(item IN LISTS libs)
        list(APPEND link_flags -l "${item}")
    endforeach()
    if(MTTR_COMPILER_DUMP)
        list(APPEND link_flags -d "${CMAKE_CURRENT_BINARY_DIR}/ir/${target}")
    endif()

    add_custom_command(
        OUTPUT ${outputs}
        COMMAND mttr::compiler link
            ${objs}
            ${link_flags}
        DEPENDS ${objs} ${libs} ${deps} $<TARGET_FILE:mttr::compiler>
        COMMENT "Linking MTTR kernels ${target}"
        USES_TERMINAL
        VERBATIM
    )
    set_source_files_properties("${embed}" PROPERTIES
        GENERATED TRUE
        OBJECT_DEPENDS "${pack}"
    )
    target_sources(${target} PRIVATE "${embed}")
endfunction()
