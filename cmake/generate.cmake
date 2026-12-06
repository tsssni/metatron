function(mtt_walk target)
    if(NOT TARGET "${target}" OR "${target}" IN_LIST visited)
        return()
    endif()
    list(APPEND visited "${target}")

    set(has_scene FALSE)
    foreach(prop LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
        get_target_property(libs "${target}" ${prop})
        if(NOT libs)
            continue()
        endif()
        foreach(lib IN LISTS libs)
            mtt_walk("${lib}")
            if("${lib}" IN_LIST scene_targets)
                set(has_scene TRUE)
            endif()
        endforeach()
    endforeach()

    if(has_scene)
        list(APPEND scene_targets "${target}")
    endif()

    foreach(prop INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES)
        get_target_property(dirs "${target}" ${prop})
        if(NOT dirs)
            continue()
        endif()
        foreach(d IN LISTS dirs)
            string(REGEX REPLACE "^\\$<BUILD_INTERFACE:(.*)>$" "\\1" d "${d}")
            if(IS_DIRECTORY "${d}")
                list(APPEND include_dirs "${d}")
                if(has_scene)
                    list(APPEND scan_dirs "${d}")
                endif()
            endif()
        endforeach()
    endforeach()

    return(PROPAGATE visited scene_targets include_dirs scan_dirs)
endfunction()

function(mtt_generate target)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    get_target_property(aliased "${target}" ALIASED_TARGET)
    if(NOT aliased)
        set(aliased "${target}")
    endif()

    set(visited)
    set(scene_targets mtt-scene mtt::scene)
    set(include_dirs)
    set(scan_dirs)
    mtt_walk("${aliased}")
    if(NOT scan_dirs)
        return()
    endif()

    list(APPEND include_dirs ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
    list(REMOVE_DUPLICATES include_dirs)
    list(REMOVE_DUPLICATES scan_dirs)

    if(TARGET mtt-build)
        set(script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../scripts/reflect.py")
    else()
        set(script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/reflect.py")
    endif()
    set(gen_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/${aliased}")
    set(args --scan-dirs ${scan_dirs} --include-dirs ${include_dirs} --output-dir "${gen_dir}")

    execute_process(
        COMMAND ${Python3_EXECUTABLE} "${script}" ${args} --list
        OUTPUT_VARIABLE gen_srcs
        COMMAND_ERROR_IS_FATAL ANY
    )
    if(NOT gen_srcs)
        return()
    endif()

    set(inputs)
    foreach(dir IN LISTS scan_dirs)
        file(GLOB_RECURSE found "${dir}/*.hpp" "${dir}/*.h")
        list(APPEND inputs ${found})
    endforeach()

    add_custom_command(
        OUTPUT ${gen_srcs}
        COMMAND Python3::Interpreter "${script}" ${args}
        DEPENDS "${script}" ${inputs}
        COMMENT "Generating reflection for ${target}"
        VERBATIM
    )
    target_sources(${aliased} PRIVATE ${gen_srcs})
endfunction()
