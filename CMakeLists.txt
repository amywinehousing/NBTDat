cmake_minimum_required(VERSION 3.16)
project(NBTExplorer VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTORCC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)
find_package(ZLIB REQUIRED)

add_library(nbt STATIC src/nbt.cc src/storage.cc)
target_include_directories(nbt PUBLIC src)
target_link_libraries(nbt PUBLIC Qt${QT_VERSION_MAJOR}::Core PRIVATE ZLIB::ZLIB)

add_library(editor STATIC src/explorer.cc src/item.cc src/dialogs.cc)
target_link_libraries(editor PUBLIC nbt Qt${QT_VERSION_MAJOR}::Widgets)

add_executable(nbtexplorer src/main.cc icons.qrc)
target_link_libraries(nbtexplorer PRIVATE editor)

include(GNUInstallDirs)
install(FILES LICENSE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/nbtexplorer)
install(TARGETS nbtexplorer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES nbtexplorer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES icons/Dead_Bush_256.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
        RENAME nbtexplorer.png)

include(CTest)
if(BUILD_TESTING)
  add_executable(nbt_test tests/nbt_test.cc)
  target_link_libraries(nbt_test PRIVATE nbt)
  add_test(NAME nbt_test COMMAND nbt_test)

  add_executable(editor_test tests/editor_test.cc icons.qrc)
  target_link_libraries(editor_test PRIVATE editor)
  add_test(NAME editor_test COMMAND editor_test -platform offscreen)
  set_tests_properties(editor_test PROPERTIES TIMEOUT 15)
endif()
