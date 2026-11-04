cmake_minimum_required(VERSION 3.16)
project(hgmemu VERSION 0.1.0 LANGUAGES C)

set(GM_VERSION_SUFFIX "-dev" CACHE STRING "Appended to the version number")
set(GM_VERSION "${PROJECT_VERSION}${GM_VERSION_SUFFIX}")

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(GM_SDL "Build the SDL2 frontend (window, sound, input)" ON)

add_executable(hgmemu
  src/main.c src/game.c src/zip.c src/config.c src/os.c src/png.c src/font.c
  src/gmaster.c src/upd7810.c src/dis7810.c src/sed1520.c)
target_compile_definitions(hgmemu PRIVATE GM_VERSION="${GM_VERSION}")
target_compile_options(hgmemu PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(WIN32)
  target_link_libraries(hgmemu PRIVATE comdlg32 shell32)
else()
  target_compile_definitions(hgmemu PRIVATE _FILE_OFFSET_BITS=64)
  target_link_libraries(hgmemu PRIVATE m)
endif()

if(GM_SDL)
  find_package(PkgConfig)
  if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 sdl2)
  endif()
  if(SDL2_FOUND)
    set_target_properties(hgmemu PROPERTIES WIN32_EXECUTABLE TRUE)
    target_compile_definitions(hgmemu PRIVATE GM_HAVE_SDL SDL_MAIN_HANDLED)
    target_include_directories(hgmemu PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_directories(hgmemu PRIVATE ${SDL2_LIBRARY_DIRS})
    target_link_libraries(hgmemu PRIVATE SDL2)
    if(WIN32 AND EXISTS "${SDL2_PREFIX}/bin/SDL2.dll")
      # so that the build folder runs with a double click
      add_custom_command(TARGET hgmemu POST_BUILD COMMAND ${CMAKE_COMMAND} -E
        copy_if_different "${SDL2_PREFIX}/bin/SDL2.dll" "$<TARGET_FILE_DIR:hgmemu>")
    endif()
  else()
    message(STATUS "SDL2 not found: headless-only build")
  endif()
endif()
