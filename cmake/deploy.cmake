function(derive unit)
    set(target mttr-${unit})
    if(NOT TARGET ${target})
        return()
    endif()
    get_property(path TARGET ${target} PROPERTY mttr-path)
    get_property(mode TARGET ${target} PROPERTY mttr-mode)
    get_property(access TARGET ${target} PROPERTY mttr-access)
    get_property(origin TARGET mttr-build PROPERTY mttr-origin)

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
        get_property(features TARGET ${target} PROPERTY mttr-features)
        foreach(feature ${features})
            if(EXISTS ${path}/src-${feature}/metatron)
                install(
                    DIRECTORY ${path}/src-${feature}/metatron/
                    DESTINATION include/metatron
                    FILES_MATCHING PATTERN "*.hpp"
                )
            endif()
        endforeach()
        if(${unit} STREQUAL "core" AND MTTR_CORE_GPU)
            install(
                DIRECTORY ${path}/src-device/metatron/
                DESTINATION include/device/metatron
                FILES_MATCHING PATTERN "*.hpp"
            )
        endif()
    elseif(${mode} STREQUAL "lib" AND EXISTS ${path}/src/include)
        install(
            DIRECTORY ${path}/src/include/
            DESTINATION include/${target}
        )
    endif()

    get_target_property(mttr_lib ${target} mttr-lib)
    if(mttr_lib)
        install(
            FILES "${mttr_lib}"
            DESTINATION lib
        )
    endif()
endfunction()

function(release)
    get_property(mttr-units TARGET mttr-build PROPERTY mttr-units)
    get_property(mttr-exts TARGET mttr-build PROPERTY mttr-exts)
    get_property(mttr-mods TARGET mttr-build PROPERTY mttr-mods)

    install(
        EXPORT metatron-targets
        FILE metatron-targets.cmake
        NAMESPACE mttr::
        DESTINATION lib/cmake/metatron
    )
    install(
        FILES ${mttr-mods}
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
    get_property(mttr-units TARGET mttr-build PROPERTY mttr-units)

    foreach(unit ${mttr-units})
        derive(${unit})
    endforeach()

    release()
endfunction()
