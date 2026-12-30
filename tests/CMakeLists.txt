find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

# Shared test helpers (synthetic FITS/XISF generation, no test cases of their
# own) — built once and linked into each test binary.
add_library(winstellar_test_helpers STATIC
    helpers/synth_fits.cpp
    helpers/synth_xisf.cpp
)
target_include_directories(winstellar_test_helpers PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(winstellar_test_helpers PUBLIC
    fits_core
    CFITSIO::cfitsio
)
set_target_properties(winstellar_test_helpers PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
)

# Convenience: one executable per logical group, linked against fits_core and
# gtest. gtest_discover_tests registers each TEST() with CTest so failures
# show file:line and `ctest -R` can target individual tests.
function(winstellar_add_test_exe name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE
        winstellar_test_helpers
        fits_core
        GTest::gtest
        GTest::gtest_main
    )
    set_target_properties(${name} PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
    )
    gtest_discover_tests(${name}
        PROPERTIES LABELS "winstellar"
        DISCOVERY_TIMEOUT 30
    )
endfunction()

# ---------- Phase 1: unit tests (pure math/parsing, no I/O) ----------------
winstellar_add_test_exe(unit_stretch    unit_stretch.cpp)
winstellar_add_test_exe(unit_headers    unit_headers.cpp)
winstellar_add_test_exe(unit_locale     unit_locale.cpp)
target_include_directories(unit_locale PRIVATE ${CMAKE_SOURCE_DIR}/fits_core/src)
winstellar_add_test_exe(unit_xisf_magic unit_xisf_magic.cpp)
winstellar_add_test_exe(unit_cache_key  unit_cache_key.cpp)
winstellar_add_test_exe(unit_debayer    unit_debayer.cpp)
winstellar_add_test_exe(unit_raw        unit_raw.cpp)
winstellar_add_test_exe(unit_export_pixels unit_export_pixels.cpp)

# Header-only inspection-rotation helpers live in viewer/src; give this one test
# access to that include dir (no link against the viewer needed).
winstellar_add_test_exe(unit_rotation   unit_rotation.cpp)
target_include_directories(unit_rotation PRIVATE ${CMAKE_SOURCE_DIR}/viewer/src)

# Export geometry checks fits_core's rotation map against that same viewer-side
# helper, so it needs the include dir too.
winstellar_add_test_exe(unit_export_geometry unit_export_geometry.cpp)
target_include_directories(unit_export_geometry PRIVATE ${CMAKE_SOURCE_DIR}/viewer/src)

# Update-check decisions: pure logic, deliberately kept free of Windows API so
# the parts that gate downloading and running an installer are unit-tested.
winstellar_add_test_exe(unit_update_info
    unit_update_info.cpp
    ${CMAKE_SOURCE_DIR}/viewer/src/UpdateInfo.cpp)
target_include_directories(unit_update_info PRIVATE ${CMAKE_SOURCE_DIR}/viewer/src)

# ---------- Phase 2: integration tests (file/buffer I/O) -------------------
winstellar_add_test_exe(integration_fits_loader integration_fits_loader.cpp)
winstellar_add_test_exe(integration_preview integration_preview.cpp)
winstellar_add_test_exe(integration_xisf        integration_xisf.cpp)
winstellar_add_test_exe(integration_raw         integration_raw.cpp)
winstellar_add_test_exe(integration_analysis    integration_analysis.cpp)
winstellar_add_test_exe(integration_cache       integration_cache.cpp)
winstellar_add_test_exe(integration_fits_export integration_fits_export.cpp)

if(NOT WIN32)
    # The Linux counterpart of the smokes below: run the real thumbnailer.
    winstellar_add_test_exe(smoke_thumbnailer smoke_thumbnailer.cpp)
    add_dependencies(smoke_thumbnailer nuxstellar-thumbnailer)
    target_compile_definitions(smoke_thumbnailer PRIVATE
        NUXSTELLAR_THUMBNAILER_PATH="$<TARGET_FILE:nuxstellar-thumbnailer>")

    winstellar_add_test_exe(columns_helper columns_helper.cpp)
    add_dependencies(columns_helper nuxstellar-columns)
    target_link_libraries(columns_helper PRIVATE nuxstellar_frame_info)
    target_compile_definitions(columns_helper PRIVATE
        NUXSTELLAR_COLUMNS_PATH="$<TARGET_FILE:nuxstellar-columns>")

    # The modules of Nautilus, Nemo and Caja, loaded by a stand-in for each.
    pkg_check_modules(GMODULE QUIET IMPORTED_TARGET gmodule-2.0)
    foreach(manager nautilus nemo caja)
        if(TARGET ${manager}-nuxstellar)
            string(TOUPPER ${manager} upper)
            winstellar_add_test_exe(columns_${manager} columns_extension.cpp)
            add_dependencies(columns_${manager} ${manager}-nuxstellar nuxstellar-columns)
            target_include_directories(columns_${manager} PRIVATE ${CMAKE_SOURCE_DIR}/linux/columns)
            target_link_libraries(columns_${manager} PRIVATE PkgConfig::${upper} PkgConfig::GMODULE)
            target_compile_definitions(columns_${manager} PRIVATE
                FM_HEADER="${manager}.h"
                COLUMNS_MODULE_PATH="$<TARGET_FILE:${manager}-nuxstellar>"
                NUXSTELLAR_COLUMNS_PATH="$<TARGET_FILE:nuxstellar-columns>")
        endif()
    endforeach()

    if(TARGET nuxstellar)
        # The real windows, driven without a display, plus the command line.
        find_package(Qt6 REQUIRED COMPONENTS Test)
        winstellar_add_test_exe(nuxstellar_viewer nuxstellar_viewer.cpp)
        add_dependencies(nuxstellar_viewer nuxstellar)
        find_package(ZLIB REQUIRED)
        target_link_libraries(nuxstellar_viewer PRIVATE nuxstellar_ui Qt6::Test ZLIB::ZLIB)
        target_compile_definitions(nuxstellar_viewer PRIVATE
            NUXSTELLAR_PATH="$<TARGET_FILE:nuxstellar>")
    endif()
    return()
endif()

# The remaining phases drive the Windows binaries (viewer, shell extension).

# ---------- Phase 3: shell-extension DLL smoke ----------------------------
# Runs after the DLL is built; locates it via $<TARGET_FILE:WinStellarShellExt>
# at test time. The test only verifies the DLL exposes the COM entry points;
# it never calls regsvr32 (would require admin).
add_executable(smoke_shell_ext smoke_shell_ext.cpp)
target_link_libraries(smoke_shell_ext PRIVATE
    GTest::gtest
    GTest::gtest_main
)
set_target_properties(smoke_shell_ext PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
)
add_dependencies(smoke_shell_ext WinStellarShellExt)
target_compile_definitions(smoke_shell_ext PRIVATE
    WINSTELLAR_SHELL_EXT_PATH="$<TARGET_FILE:WinStellarShellExt>"
)
gtest_discover_tests(smoke_shell_ext
    PROPERTIES LABELS "winstellar;smoke"
    DISCOVERY_TIMEOUT 30
)

# ---------- Phase 4: viewer --check smoke ---------------------------------
# Launches WinStellar.exe --check <synthetic FITS> as a child process and
# verifies the exit code. The path is baked in at compile time via a generator
# expression so it stays correct under multi-config (Debug/Release).
add_executable(smoke_viewer smoke_viewer.cpp)
target_link_libraries(smoke_viewer PRIVATE
    winstellar_test_helpers
    GTest::gtest
    GTest::gtest_main
)
set_target_properties(smoke_viewer PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
)
add_dependencies(smoke_viewer WinStellar)
target_compile_definitions(smoke_viewer PRIVATE
    WINSTELLAR_EXE_PATH="$<TARGET_FILE:WinStellar>"
)
gtest_discover_tests(smoke_viewer
    PROPERTIES LABELS "winstellar;smoke"
    DISCOVERY_TIMEOUT 60
)

# ---------- Phase 5: viewer --export smoke ---------------------------------
# The only automated coverage of the WIC lane: encoding needs COM, a real
# encoder and a real file, so it runs the shipped executable as a child.
add_executable(smoke_export smoke_export.cpp)
target_link_libraries(smoke_export PRIVATE
    winstellar_test_helpers
    GTest::gtest
    GTest::gtest_main
)
set_target_properties(smoke_export PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
)
add_dependencies(smoke_export WinStellar)
target_compile_definitions(smoke_export PRIVATE
    WINSTELLAR_EXE_PATH="$<TARGET_FILE:WinStellar>"
)
# The LABELS property matters: scripts/test.ps1 and CI filter on
# --label-regex winstellar, so a target without it builds and never runs.
gtest_discover_tests(smoke_export
    PROPERTIES LABELS "winstellar;smoke"
    DISCOVERY_TIMEOUT 60
)

# ---------- Phase 6: update-check smoke -----------------------------------
# Live check against the release server. Skips (never fails) without network.
add_executable(smoke_update smoke_update.cpp)
target_link_libraries(smoke_update PRIVATE GTest::gtest GTest::gtest_main)
set_target_properties(smoke_update PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
)
add_dependencies(smoke_update WinStellar)
target_compile_definitions(smoke_update PRIVATE
    WINSTELLAR_EXE_PATH="$<TARGET_FILE:WinStellar>"
)
gtest_discover_tests(smoke_update
    PROPERTIES LABELS "winstellar;smoke"
    DISCOVERY_TIMEOUT 60
)
