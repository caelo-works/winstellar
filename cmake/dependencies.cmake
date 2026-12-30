# Third-party libraries of fits_core, under the target names vcpkg gives them.
#
# Windows gets them from vcpkg, whose packages ship CMake configs. Linux uses
# the distribution's packages, where CFITSIO and LibRaw only provide pkg-config
# files, so the same target names are recreated on top of those.

if(WIN32)
    find_package(cfitsio CONFIG REQUIRED)
    find_package(unofficial-sqlite3 CONFIG REQUIRED)
    find_package(libraw CONFIG REQUIRED)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(CFITSIO REQUIRED IMPORTED_TARGET cfitsio)
    add_library(CFITSIO::cfitsio ALIAS PkgConfig::CFITSIO)

    pkg_check_modules(LIBRAW_R REQUIRED IMPORTED_TARGET libraw_r)
    add_library(libraw::raw_r ALIAS PkgConfig::LIBRAW_R)

    pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
    add_library(unofficial::sqlite3::sqlite3 ALIAS PkgConfig::SQLITE3)
endif()
find_package(pugixml CONFIG REQUIRED)
