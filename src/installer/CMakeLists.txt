# The first install of the open firmware on a stock Mbox 2 Mini over USB, through the update (DFU) mode of Avid's own
# firmware: the shared sequence, one USB side for Windows and one (libusb) for Linux and macOS.
set(MBOX2_FIRMWARE ${PROJECT_SOURCE_DIR}/firmware/out/mbox2-open.bin CACHE FILEPATH "The firmware image to build into the installer")

set(STATIC_RUNTIME "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(mbox2flash STATIC dfu.cpp flash.cpp image.cpp)
target_include_directories(mbox2flash PUBLIC ${PROJECT_SOURCE_DIR}/src)
if(WIN32)
  target_sources(mbox2flash PRIVATE usb_win.cpp)
  target_compile_definitions(mbox2flash PRIVATE UNICODE _UNICODE)
  target_compile_definitions(mbox2flash PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(mbox2flash PUBLIC winusb setupapi cfgmgr32 newdev advapi32 ole32)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
  target_sources(mbox2flash PRIVATE usb_libusb.cpp)
  target_link_libraries(mbox2flash PUBLIC PkgConfig::LIBUSB)
endif()
set_target_properties(mbox2flash PROPERTIES MSVC_RUNTIME_LIBRARY ${STATIC_RUNTIME})

if(EXISTS ${MBOX2_FIRMWARE})
  add_custom_command(OUTPUT firmware.cpp
    COMMAND ${CMAKE_COMMAND} -DIMAGE=${MBOX2_FIRMWARE} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/firmware.cpp
            -P ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake
    DEPENDS ${MBOX2_FIRMWARE} embed.cmake)
  add_executable(mbox2-install cli.cpp ${CMAKE_CURRENT_BINARY_DIR}/firmware.cpp)
  target_link_libraries(mbox2-install PRIVATE mbox2flash)
  set_target_properties(mbox2-install PROPERTIES MSVC_RUNTIME_LIBRARY ${STATIC_RUNTIME})
  if(MSVC)  # administrator: putting WinUSB on the update interface, and the hub's port cycle
    target_link_options(mbox2-install PRIVATE "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'")
  endif()
else()
  message(STATUS "No firmware image at ${MBOX2_FIRMWARE}: skipping mbox2-install")
endif()

# The DFU download, and the whole sequence, against simulated devices.
foreach(test dfu_test flash_test)
  add_executable(mbox2-installer_${test} ${test}.cpp)
  target_link_libraries(mbox2-installer_${test} PRIVATE mbox2flash)
  set_target_properties(mbox2-installer_${test} PROPERTIES MSVC_RUNTIME_LIBRARY ${STATIC_RUNTIME})
endforeach()
