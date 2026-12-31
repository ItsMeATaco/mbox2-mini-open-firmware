# mbox2-mini-setup: the graphical installer and Mbox Hub for Linux in one file. SDL and NanoVG are built in, with the
# fonts; what the desktop provides (X11 or Wayland, OpenGL, libpulse) is loaded at run time.
if(NOT EXISTS ${MBOX2_FIRMWARE})
  message(STATUS "No firmware image at ${MBOX2_FIRMWARE}: skipping mbox2-mini-setup")
  return()
endif()
enable_language(C ASM)
include(FetchContent)

FetchContent_Declare(sdl URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
  URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)
FetchContent_Declare(nanovg URL https://github.com/memononen/nanovg/archive/ce3bf745eb2d2dbc14a50bf2446783f691ac4353.tar.gz
  URL_HASH SHA256=655fe16920f1d2ec0895adf3a0eed1d3d0403cc4e2de247f3600d136f206a520)
FetchContent_Declare(inter URL https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip
  URL_HASH SHA256=9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e)
FetchContent_Declare(jetbrainsmono URL https://github.com/JetBrains/JetBrainsMono/releases/download/v2.304/JetBrainsMono-2.304.zip
  URL_HASH SHA256=6f6376c6ed2960ea8a963cd7387ec9d76e3f629125bc33d1fdcd7eb7012f7bbf)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
foreach(part AUDIO CAMERA GPU HAPTIC HIDAPI JOYSTICK POWER RENDER SENSOR VULKAN KMSDRM OPENGLES INSTALL)
  set(SDL_${part} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)  # simulated input
FetchContent_MakeAvailable(sdl nanovg inter jetbrainsmono)

file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/THIRD-PARTY.txt "Software and fonts inside mbox2-mini-setup, and their licenses.\n")
foreach(part "SDL 3.4.22|${sdl_SOURCE_DIR}/LICENSE.txt" "NanoVG|${nanovg_SOURCE_DIR}/LICENSE.txt"
    "Inter 4.1|${inter_SOURCE_DIR}/LICENSE.txt" "JetBrains Mono 2.304|${jetbrainsmono_SOURCE_DIR}/OFL.txt")
  string(REPLACE "|" ";" part "${part}")
  list(GET part 0 name)
  list(GET part 1 license)
  file(READ ${license} text)
  file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/THIRD-PARTY.txt "\n======== ${name} ========\n\n${text}")
endforeach()

find_package(PkgConfig REQUIRED)
pkg_check_modules(PULSE REQUIRED libpulse)  # the headers

add_executable(mbox2-mini-setup
  ../installer/app.cpp ../installer/app_linux.cpp ${PROJECT_BINARY_DIR}/src/installer/firmware.cpp
  ../hub/analysis.cpp ../hub/analyzer.cpp ../hub/app_linux.cpp ../hub/device_link.cpp ../hub/eeprom.cpp
  ../hub/maintenance_linux.cpp ../hub/model.cpp ../hub/setup_linux.cpp ../hub/sound_server.cpp ../hub/sysfs.cpp
  ../hub/system_probe_linux.cpp ../hub/text.cpp ../hub/ui.cpp
  ../ui/canvas_nvg.cpp ../ui/window_sdl.cpp ../ui/fonts.S ${nanovg_SOURCE_DIR}/src/nanovg.c)
set_source_files_properties(${PROJECT_BINARY_DIR}/src/installer/firmware.cpp PROPERTIES GENERATED TRUE)
add_dependencies(mbox2-mini-setup mbox2-install)
set_source_files_properties(../ui/fonts.S PROPERTIES COMPILE_DEFINITIONS
  "FONT_TEXT=\"${inter_SOURCE_DIR}/extras/ttf/Inter-Regular.ttf\";FONT_CAPS=\"${inter_SOURCE_DIR}/extras/ttf/Inter-SemiBold.ttf\";FONT_DISPLAY=\"${inter_SOURCE_DIR}/extras/ttf/InterDisplay-SemiBold.ttf\";FONT_MONO=\"${jetbrainsmono_SOURCE_DIR}/fonts/ttf/JetBrainsMono-Regular.ttf\";ICON_PNG=\"${PROJECT_SOURCE_DIR}/src/ui/icon/mbox.png\"")
target_include_directories(mbox2-mini-setup PRIVATE ${PROJECT_SOURCE_DIR}/src ${nanovg_SOURCE_DIR}/src)
target_include_directories(mbox2-mini-setup SYSTEM PRIVATE ${PULSE_INCLUDE_DIRS})
target_compile_definitions(mbox2-mini-setup PRIVATE MBOX2_VERSION="${PROJECT_VERSION}" MBOX2_REPOSITORY="${MBOX2_REPOSITORY}")
target_compile_options(mbox2-mini-setup PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>)
target_link_libraries(mbox2-mini-setup PRIVATE mbox2flash SDL3::SDL3-static dl pthread)
target_link_options(mbox2-mini-setup PRIVATE -static-libstdc++ -static-libgcc)
