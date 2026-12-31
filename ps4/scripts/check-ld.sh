#!/bin/sh
# Links FFmpeg's configure checks against the PS4 libraries, so they find only what exists.
T=$OO_PS4_TOOLCHAIN
out=a.out
objects=
while [ $# -gt 0 ]; do
    case $1 in
    -o) out=$2; shift ;;
    *.o | *.a) objects="$objects $1" ;;
    -l*) objects="$objects $1" ;;
    esac
    shift
done
exec ld.lld -m elf_x86_64 -pie --script "$T/link.x" --eh-frame-hdr -L"$T/lib" "$T/lib/crt1.o" \
    $objects -lkernel -lc -lclang_rt.builtins-x86_64 -o "$out"
