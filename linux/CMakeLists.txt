# NuxStellar: the Linux edition of WinStellar.
#
#   viewer/       standalone viewer (Qt 6)
#   thumbnailer/  freedesktop thumbnailer: GNOME Files, Nemo, Caja, Thunar,
#                 PCManFM-Qt, COSMIC Files, and Dolphin as a fallback
#   kde/          native Dolphin thumbnail plugin (runs in KIO's own worker)
#   columns/      sortable columns for Nautilus, Nemo and Caja
#   man/          manual pages
#   packaging/    Debian and Ubuntu packages
#   mime/         file types the desktop does not know yet

include(GNUInstallDirs)

option(NUXSTELLAR_BUILD_VIEWER "Build the standalone viewer (needs Qt 6)" ON)
option(NUXSTELLAR_BUILD_KDE "Build the Dolphin thumbnail plugin (needs KDE Frameworks 6)" ON)

add_library(nuxstellar_thumbnail STATIC common/thumbnail.cpp)
target_include_directories(nuxstellar_thumbnail PUBLIC common)
target_link_libraries(nuxstellar_thumbnail PUBLIC fits_core)
set_target_properties(nuxstellar_thumbnail PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(nuxstellar_frame_info STATIC common/frame_info.cpp)
target_include_directories(nuxstellar_frame_info PUBLIC common)
target_link_libraries(nuxstellar_frame_info PUBLIC fits_core)

add_subdirectory(thumbnailer)
add_subdirectory(columns)
if(NUXSTELLAR_BUILD_VIEWER)
    add_subdirectory(viewer)
endif()
if(NUXSTELLAR_BUILD_KDE)
    add_subdirectory(kde)
endif()

install(FILES mime/nuxstellar.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages)
