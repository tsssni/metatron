function(derive unit)
    set(target mtt-${unit})
    if(NOT TARGET ${target})
        return()
    endif()
    get_property(path TARGET ${target} PROPERTY mtt-path)
    get_property(mode TARGET ${target} PROPERTY mtt-mode)
    get_property(access TARGET ${target} PROPERTY mtt-access)
    get_property(origin TARGET mtt-build PROPERTY mtt-origin)

    if(${mode} STREQUAL "bin")
        set_target_properties(${target} PROPERTIES INSTALL_RPATH "${origin}/../lib")
    elseif(${mode} STREQUAL "lib" OR (${mode} STREQUAL "src" AND NOT ${access} STREQUAL "INTERFACE"))
        set_target_properties(${target} PROPERTIES INSTALL_RPATH "${origin}")
    endif()

    if(EXISTS ${path}/include)
        install(
            TARGETS ${target}
            EXPORT metatron-targets
            RUNTIME DESTINATION bin
            LIBRARY DESTINATION lib
            INCLUDES DESTINATION include/${target}
        )
    else()
        install(
            TARGETS ${target}
            EXPORT metatron-targets
            RUNTIME DESTINATION bin
            LIBRARY DESTINATION lib
        )
    endif()

    if(${mode} STREQUAL "src")
        if(EXISTS ${path}/src/metatron)
            install(
                DIRECTORY ${path}/src/metatron/
                DESTINATION include/metatron
                FILES_MATCHING PATTERN "*.hpp"
            )
        endif()
        get_property(features TARGET ${target} PROPERTY mtt-features)
        foreach(feature ${features})
            if(EXISTS ${path}/src-${feature}/metatron)
                install(
                    DIRECTORY ${path}/src-${feature}/metatron/
                    DESTINATION include/metatron
                    FILES_MATCHING PATTERN "*.hpp"
                )
            endif()
        endforeach()
        if(${unit} STREQUAL "core" AND MTT_CORE_GPU)
            install(
                DIRECTORY ${path}/src-device/metatron/
                DESTINATION include/device/metatron
                FILES_MATCHING PATTERN "*.hpp"
            )
        endif()
        get_property(bitcode TARGET ${target} PROPERTY mtt-bitcode)
        if(bitcode)
            install(
                FILES ${bitcode}
                DESTINATION lib
            )
        endif()
    elseif(${mode} STREQUAL "lib" AND EXISTS ${path}/src/include)
        install(
            DIRECTORY ${path}/src/include/
            DESTINATION include/${target}
        )
    endif()
endfunction()

function(release)
    get_property(mtt-units TARGET mtt-build PROPERTY mtt-units)
    get_property(mtt-exts TARGET mtt-build PROPERTY mtt-exts)
    get_property(mtt-mods TARGET mtt-build PROPERTY mtt-mods)

    install(
        EXPORT metatron-targets
        FILE metatron-targets.cmake
        NAMESPACE mtt::
        DESTINATION lib/cmake/metatron
    )
    install(
        FILES ${mtt-mods}
        DESTINATION lib/cmake/metatron
    )

    include(CMakePackageConfigHelpers)
    configure_package_config_file(
        cmake/metatron-config.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/metatron-config.cmake
        INSTALL_DESTINATION lib/cmake/metatron
    )
    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/metatron-version.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )

    install(
        FILES
            ${CMAKE_CURRENT_BINARY_DIR}/metatron-config.cmake
            ${CMAKE_CURRENT_BINARY_DIR}/metatron-version.cmake
            ${CMAKE_CURRENT_LIST_DIR}/cmake/metatron-compile.cmake
        DESTINATION lib/cmake/metatron
    )
    install(
        DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/share/
        DESTINATION share
    )
endfunction()

function(deploy)
    get_property(mtt-units TARGET mtt-build PROPERTY mtt-units)

    foreach(unit ${mtt-units})
        derive(${unit})
    endforeach()

    release()
endfunction()
