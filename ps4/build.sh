#!/bin/sh
# Builds the engine as a static library for the PS4. Needs OO_PS4_TOOLCHAIN (OpenOrbis v0.5.4),
# a nightly Rust with rust-src, clang and llvm-ar.
set -eu
: "${OO_PS4_TOOLCHAIN:?set OO_PS4_TOOLCHAIN to the OpenOrbis PS4Toolchain directory}"
cd "$(dirname "$0")/engine"

# The console's struct stat and struct dirent are the ones from before FreeBSD 12.
export RUST_LIBC_UNSTABLE_FREEBSD_VERSION=11
export CC_x86_64_unknown_freebsd=clang
export AR_x86_64_unknown_freebsd=llvm-ar
export CFLAGS_x86_64_unknown_freebsd="--target=x86_64-pc-freebsd12-elf -fPIC -isysroot $OO_PS4_TOOLCHAIN -isystem $OO_PS4_TOOLCHAIN/include"
cargo +nightly build --release -Z build-std=std,panic_abort --target x86_64-unknown-freebsd
