/* The fonts and the icon; CMake defines their paths. */
#define FONT(name, file) \
  .globl name; .globl name##_end; .balign 16; name: .incbin file; name##_end: .byte 0;
  .section .rodata
  FONT(font_text, FONT_TEXT)
  FONT(font_caps, FONT_CAPS)
  FONT(font_display, FONT_DISPLAY)
  FONT(font_mono, FONT_MONO)
  .globl icon_png; .globl icon_png_end
icon_png: .incbin ICON_PNG
icon_png_end: .byte 0
  .section .note.GNU-stack, "", %progbits
