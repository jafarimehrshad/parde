cmake_minimum_required(VERSION 3.20)
project(parde VERSION 1.2.0 LANGUAGES CXX RC)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(parde WIN32
  src/main.cpp
  src/app.cpp
  src/clip.cpp
  src/common.cpp
  src/decoder.cpp
  src/desktop.cpp
  src/dialogs.cpp
  src/graphics.cpp
  src/importer.cpp
  src/player.cpp
  src/presenter.cpp
  src/screens.cpp
  src/settings.cpp
  src/visibility.cpp
  src/parde.rc)

# INITGUID puts the interface identifiers into the program itself, because the
# MinGW libraries leave some of them out.
target_compile_definitions(parde PRIVATE
  UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN INITGUID
  WINVER=0x0A00 _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A00000C)
target_compile_options(parde PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-missing-field-initializers>)
set_source_files_properties(src/parde.rc PROPERTIES OBJECT_DEPENDS
  "${CMAKE_SOURCE_DIR}/src/parde.manifest;${CMAKE_SOURCE_DIR}/src/parde.ico")

# -static keeps the compiler's own libraries inside, so one file is all there is.
target_link_options(parde PRIVATE -static -municode $<$<CONFIG:Release>:-s>)
target_link_libraries(parde PRIVATE
  advapi32 comctl32 d3d11 dcomp dwmapi dxgi gdi32 mf mfplat mfreadwrite mfuuid
  ole32 oleaut32 shell32 shlwapi user32 uuid wtsapi32)
