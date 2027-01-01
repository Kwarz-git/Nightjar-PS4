// The files scripts/gen-assets.py draws, built into the program.
    .section .rodata
    .macro asset name, file
    .globl \name
    .globl \name\()_end
    .balign 16
\name:
    .incbin "\file"
\name\()_end:
    .endm
    asset font_data, "assets/font.bin"
    asset logo_small, "assets/logo_small.bin"
    asset logo_big, "assets/logo_big.bin"
