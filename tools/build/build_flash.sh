#!/bin/sh
# Builds the Flash player shared library (zohar-flash, based on Ruffle) with no network code,
# software H.263 video decoding, offscreen wgpu rendering and pull audio mixing.
# The result goes to third_party/_cache/flash-<rev>-<abi>-<platform>/ and is picked up by cmake/Flash.cmake.
#
# Needs: cargo + rustc (channel pinned by third_party/zohar_flash/rust-toolchain.toml).
# On Windows, run with the MSVC Rust toolchain (x86_64-pc-windows-msvc or aarch64-pc-windows-msvc).
# Usage: tools/build/build_flash.sh
set -eu

RUFFLE_REV=df4e469f
FLASH_ABI=v1

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
CRATE="$ROOT/third_party/zohar_flash"
CACHE="${ZOHAR_DEP_CACHE:-$ROOT/third_party/_cache}"
SYSTEM=$(uname -s)
RAW_ARCH=$(uname -m | tr '[:upper:]' '[:lower:]')
case "$RAW_ARCH" in
amd64|x64|x86_64) ARCH=x86_64 ;;
aarch64|arm64)    ARCH=arm64 ;;
*)                ARCH="$RAW_ARCH" ;;
esac

IS_WINDOWS=0
case "$SYSTEM" in
MINGW*|MSYS*|CLANG*|UCRT*|CYGWIN*)
    IS_WINDOWS=1
    case "$ARCH" in
    x86_64)
        PLATFORM=windows-x86_64
        TARGET=x86_64-pc-windows-msvc
        ;;
    arm64)
        PLATFORM=windows-arm64
        TARGET=aarch64-pc-windows-msvc
        ;;
    *) echo "error: no Windows build for $RAW_ARCH" >&2; exit 1 ;;
    esac
    LIB_SRC="zohar_flash.dll"
    LIB_DST="zohar-flash.dll"
    ;;
Darwin)
    PLATFORM="darwin-$ARCH"
    TARGET=""
    LIB_SRC="libzohar_flash.dylib"
    LIB_DST="zohar-flash.dylib"
    ;;
*)
    PLATFORM="$(echo "$SYSTEM" | tr '[:upper:]' '[:lower:]')-$ARCH"
    TARGET=""
    LIB_SRC="libzohar_flash.so"
    LIB_DST="zohar-flash.so"
    ;;
esac

PREFIX="$CACHE/flash-$RUFFLE_REV-$FLASH_ABI-$PLATFORM"
TARGET_DIR="$CACHE/_flash-target-$PLATFORM"

if [ -f "$PREFIX/.complete" ] && [ "${ZOHAR_FLASH_FORCE:-0}" != "1" ]; then
    echo "already built: $PREFIX"
    exit 0
fi

if [ "$IS_WINDOWS" = "1" ] && [ -n "${USERPROFILE:-}" ]; then
    DEFAULT_HOME="$USERPROFILE"
else
    DEFAULT_HOME="${HOME:-}"
fi
CARGO_HOME_DIR="${CARGO_HOME:-$DEFAULT_HOME/.cargo}"
RUSTUP_HOME_DIR="${RUSTUP_HOME:-$DEFAULT_HOME/.rustup}"

# Remap every machine-local path out of the compiled binary so legal_scan.py archive finds no
# paths of the build machine in panic strings or crate metadata.
# Use CARGO_ENCODED_RUSTFLAGS (\x1f-separated) so spaces in paths never break builds, and list
# broader prefixes ($HOME) before more specific ones ($CARGO_HOME, $RUSTUP_HOME, $ROOT) because
# rustc applies the last matching --remap-path-prefix.
SEP=$(printf '\037')
ENCODED="${CARGO_ENCODED_RUSTFLAGS:-}"
if [ -z "$ENCODED" ] && [ -n "${RUSTFLAGS:-}" ]; then
    for flag in $RUSTFLAGS; do
        ENCODED="${ENCODED:+$ENCODED$SEP}$flag"
    done
fi

add_rustflag() {
    ENCODED="${ENCODED:+$ENCODED$SEP}$1"
}

add_remap() {
    src="$1"
    dst="$2"
    [ -n "$src" ] || return 0
    if [ "$IS_WINDOWS" = "1" ] && command -v cygpath >/dev/null 2>&1; then
        win_path=$(cygpath -w "$src")
        mix_path=$(cygpath -m "$src")
        add_rustflag "--remap-path-prefix=$win_path=$dst"
        if [ "$mix_path" != "$win_path" ]; then
            add_rustflag "--remap-path-prefix=$mix_path=$dst"
        fi
    else
        add_rustflag "--remap-path-prefix=$src=$dst"
    fi
}

if [ -n "${HOME:-}" ]; then
    add_remap "$HOME" "/home"
fi
if [ "$IS_WINDOWS" = "1" ] && [ -n "${USERPROFILE:-}" ]; then
    add_remap "$USERPROFILE" "/home"
fi
add_remap "$CARGO_HOME_DIR" "/cargo"
add_remap "$RUSTUP_HOME_DIR" "/rustup"
add_remap "$ROOT" "."
add_remap "$TARGET_DIR" "/target"

export CARGO_ENCODED_RUSTFLAGS="$ENCODED"
unset RUSTFLAGS

if [ "$IS_WINDOWS" = "1" ] && command -v cygpath >/dev/null 2>&1; then
    export CARGO_TARGET_DIR="$(cygpath -w "$TARGET_DIR")"
else
    export CARGO_TARGET_DIR="$TARGET_DIR"
fi

echo "== zohar-flash ($RUFFLE_REV / $PLATFORM)"
cd "$CRATE"
if [ "$IS_WINDOWS" = "1" ]; then
    MSYS_NO_PATHCONV=1 cargo build --release --locked --target "$TARGET"
    BUILT="$TARGET_DIR/$TARGET/release/$LIB_SRC"
elif [ -n "$TARGET" ]; then
    cargo build --release --locked --target "$TARGET"
    BUILT="$TARGET_DIR/$TARGET/release/$LIB_SRC"
else
    cargo build --release --locked
    BUILT="$TARGET_DIR/release/$LIB_SRC"
fi

if [ ! -f "$BUILT" ]; then
    echo "error: expected built library at $BUILT" >&2
    exit 1
fi

rm -rf "$PREFIX"
mkdir -p "$PREFIX"
cp "$BUILT" "$PREFIX/$LIB_DST"

if [ "$SYSTEM" = "Darwin" ]; then
    install_name_tool -id "@rpath/$LIB_DST" "$PREFIX/$LIB_DST"
    codesign --force --sign - "$PREFIX/$LIB_DST"
fi

touch "$PREFIX/.complete"
echo "done: $PREFIX/$LIB_DST"
