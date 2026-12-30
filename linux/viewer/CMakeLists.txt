# NuxStellar, the standalone viewer: Qt 6 Widgets on top of fits_core.

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets DBus)
find_package(ZLIB REQUIRED)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# Everything except main(), so the tests can drive the real windows.
add_library(nuxstellar_ui STATIC
    about_dialog.cpp       about_dialog.h
    aberration_window.cpp  aberration_window.h
    background_window.cpp  background_window.h
    exporter.cpp           exporter.h
    file_info.cpp          file_info.h
    folder_model.cpp       folder_model.h
    folder_panel.cpp       folder_panel.h
    frame.cpp              frame.h
    headless.cpp           headless.h
    histogram_window.cpp   histogram_window.h
    image_view.cpp         image_view.h
    job_runner.cpp         job_runner.h
    main_window.cpp        main_window.h
    side_panel.cpp         side_panel.h
    theme.cpp              theme.h
    tiff_writer.cpp        tiff_writer.h
    tilt_window.cpp        tilt_window.h
    tool_window.cpp        tool_window.h
)
target_include_directories(nuxstellar_ui
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${CMAKE_SOURCE_DIR}/viewer/src)   # InspectRotation.h, shared with Windows
target_link_libraries(nuxstellar_ui PUBLIC nuxstellar_frame_info Qt6::Widgets PRIVATE Qt6::DBus ZLIB::ZLIB)
target_compile_definitions(nuxstellar_ui PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_KEYWORDS)

add_executable(nuxstellar main.cpp nuxstellar.qrc)
target_link_libraries(nuxstellar PRIVATE nuxstellar_ui)

if(WINSTELLAR_IPO_OK)
    set_property(TARGET nuxstellar_ui nuxstellar
                 PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
endif()

install(TARGETS nuxstellar RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ../man/nuxstellar.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
install(FILES works.caelo.NuxStellar.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
foreach(size 16 24 32 48 64 128 256)
    install(FILES icons/${size}.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
            RENAME works.caelo.NuxStellar.png)
endforeach()
