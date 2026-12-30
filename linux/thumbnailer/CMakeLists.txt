find_package(PNG REQUIRED)

add_executable(nuxstellar-thumbnailer main.cpp)
target_link_libraries(nuxstellar-thumbnailer PRIVATE nuxstellar_thumbnail PNG::PNG)

configure_file(nuxstellar.thumbnailer.in nuxstellar.thumbnailer @ONLY)

# GNOME runs thumbnailers in a sandbox where only /usr is visible, so the
# binary has to live there: this does not work from /opt or a home directory.
install(TARGETS nuxstellar-thumbnailer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ../man/nuxstellar-thumbnailer.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/nuxstellar.thumbnailer
        DESTINATION ${CMAKE_INSTALL_DATADIR}/thumbnailers)
