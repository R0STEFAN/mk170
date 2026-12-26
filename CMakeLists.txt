cmake_minimum_required(VERSION 3.21)
project(mk170 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi-hidraw)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB mk170_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM mk170_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(mk170_core STATIC ${mk170_sources})
target_include_directories(mk170_core PUBLIC src)
target_link_libraries(mk170_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus PkgConfig::HIDAPI)
target_compile_options(mk170_core PUBLIC -Wall -Wextra)

add_executable(mk170 src/main.cpp src/resources.qrc)
target_link_libraries(mk170 PRIVATE mk170_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(mk170_tests tests/mk170_tests.cpp src/resources.qrc)
target_link_libraries(mk170_tests PRIVATE mk170_core Qt6::Test)
add_test(NAME mk170_tests COMMAND mk170_tests)
set_tests_properties(mk170_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS mk170 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/mk170.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/mk170.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/mk170)
