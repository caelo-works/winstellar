# Columns for the GTK file managers: one small module each, loaded into the
# file manager, and one program that reads the files for all of them.

add_executable(nuxstellar-columns helper.cpp)
target_link_libraries(nuxstellar-columns PRIVATE nuxstellar_frame_info)
install(TARGETS nuxstellar-columns RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})

enable_language(C)

# Each is built when its development package is there; NUXSTELLAR_REQUIRE_COLUMNS
# turns a missing one into an error, for builds that must have all three.
option(NUXSTELLAR_REQUIRE_COLUMNS "Fail unless the Nautilus, Nemo and Caja modules can all be built" OFF)

function(add_file_manager name package)
    if(NUXSTELLAR_REQUIRE_COLUMNS)
        set(required REQUIRED)
    endif()
    string(TOUPPER ${name} upper)
    pkg_check_modules(${upper} ${required} QUIET IMPORTED_TARGET GLOBAL ${package})
    if(NOT ${upper}_FOUND)
        message(STATUS "Columns for ${name}: skipped, ${package} not found")
        return()
    endif()
    # Its own module folder, moved under our prefix.
    pkg_get_variable(folder ${package} extensiondir)
    pkg_get_variable(prefix ${package} prefix)
    file(RELATIVE_PATH folder ${prefix} ${folder})
    message(STATUS "Columns for ${name}: ${folder}")

    set(target ${name}-nuxstellar)
    add_library(${target} MODULE extension.c)
    target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/linux/common)
    target_compile_features(${target} PRIVATE c_std_11)
    target_compile_definitions(${target} PRIVATE
        FM_HEADER="${name}.h"
        NUXSTELLAR_COLUMNS_HELPER="${CMAKE_INSTALL_FULL_LIBEXECDIR}/nuxstellar-columns")
    target_link_libraries(${target} PRIVATE PkgConfig::${upper})
    set_target_properties(${target} PROPERTIES PREFIX "lib")
    install(TARGETS ${target} LIBRARY DESTINATION ${folder})
endfunction()

add_file_manager(nautilus libnautilus-extension-4)
add_file_manager(nemo libnemo-extension)
add_file_manager(caja libcaja-extension)
