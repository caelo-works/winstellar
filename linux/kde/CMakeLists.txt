find_package(Qt6 REQUIRED COMPONENTS Gui)
find_package(KF6CoreAddons 6.0 REQUIRED)
find_package(KF6KIO 6.0 REQUIRED)

set(CMAKE_AUTOMOC ON)

# Qt's own plugin directory, relative to the prefix: the only place KIO looks.
set(KDE_INSTALL_PLUGINDIR "${QT6_INSTALL_PLUGINS}")

# Without this the macro builds a static plugin and installs nothing.
set(BUILD_SHARED_LIBS ON)

kcoreaddons_add_plugin(nuxstellarthumbnail
    SOURCES nuxstellarthumbnail.cpp nuxstellarthumbnail.h
    INSTALL_NAMESPACE "kf6/thumbcreator")
target_link_libraries(nuxstellarthumbnail PRIVATE
    nuxstellar_thumbnail Qt6::Gui KF6::CoreAddons KF6::KIOGui)
# KDE plugins carry no "lib" prefix: the file name is the plugin id.
set_target_properties(nuxstellarthumbnail PROPERTIES PREFIX "")
