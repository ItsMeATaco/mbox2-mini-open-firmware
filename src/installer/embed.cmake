# Writes the firmware image into a C++ source: cmake -DIMAGE=mbox2-open.bin -DOUT=firmware.cpp -P embed.cmake
file(READ ${IMAGE} hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],))" "\\1\n" bytes "${bytes}")
file(WRITE ${OUT} "// Generated from ${IMAGE}\n#include \"installer/firmware.h\"\nextern const unsigned char kFirmware[] = {\n${bytes}};\nextern const size_t kFirmwareSize = sizeof kFirmware;\n")
