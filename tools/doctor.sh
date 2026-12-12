#!/bin/sh
# doctor.sh - checks that everything needed to build and run Guar is installed.
# Run it with:  make doctor   (or: sh tools/doctor.sh)

problems=0

ok()   { printf '  [ ok ] %s\n' "$1"; }
bad()  { printf '  [FAIL] %s\n         fix: %s\n' "$1" "$2"; problems=$((problems + 1)); }
note() { printf '  [ -- ] %s\n         %s\n' "$1" "$2"; }

echo "Wii toolchain (required to build)"
if [ -n "$DEVKITPRO" ] && [ -d "$DEVKITPRO" ]; then
    ok "DEVKITPRO=$DEVKITPRO"
else
    bad "DEVKITPRO is not set or doesn't exist" \
        "install devkitPro's wii-dev (docs/development.md, Setup), then log out and back in, or: source /etc/profile.d/devkit-env.sh"
fi
if [ -n "$DEVKITPPC" ] && [ -x "$DEVKITPPC/bin/powerpc-eabi-gcc" ]; then
    ok "devkitPPC compiler: $("$DEVKITPPC/bin/powerpc-eabi-gcc" --version | head -n 1)"
else
    bad "devkitPPC compiler not found (DEVKITPPC=${DEVKITPPC:-unset})" "sudo pacman -S wii-dev"
fi
if [ -n "$DEVKITPRO" ] && [ -f "$DEVKITPRO/libogc/lib/wii/libogc.a" ]; then
    ok "libogc"
else
    bad "libogc not found" "sudo pacman -S wii-dev"
fi
for tool in elf2dol wiiload; do
    if [ -n "$DEVKITPRO" ] && [ -x "$DEVKITPRO/tools/bin/$tool" ]; then
        ok "$tool"
    else
        bad "$tool not found" "sudo pacman -S wii-dev"
    fi
done

echo "PC tools (required for the converter and tests)"
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sys; sys.exit(sys.version_info < (3, 9))'; then
    ok "$(python3 --version)"
else
    bad "Python 3.9 or newer not found" "sudo pacman -S python"
fi
if command -v cc >/dev/null 2>&1; then
    ok "host C compiler (for tests/host)"
else
    bad "no host C compiler" "sudo pacman -S --needed base-devel"
fi
if command -v c++ >/dev/null 2>&1 && printf '#include <string_view>\nint main(){std::string_view s="a";return !s.starts_with("a");}\n' | c++ -std=c++20 -x c++ -o /dev/null - >/dev/null 2>&1; then
    ok "host C++20 compiler (for make scriptc and tests/host)"
else
    bad "no host C++ compiler that knows C++20" "sudo pacman -S --needed gcc"
fi
if command -v git >/dev/null 2>&1; then ok "git"; else bad "git not found" "sudo pacman -S git"; fi

echo "Running (need at least one)"
dolphin_cmd=${DOLPHIN:-dolphin-emu}
if command -v "${dolphin_cmd%% *}" >/dev/null 2>&1; then
    ok "Dolphin: $dolphin_cmd"
else
    note "Dolphin not found ($dolphin_cmd)" "for the emulator: sudo pacman -S dolphin-emu"
fi
if [ -n "$WIILOAD" ]; then
    ok "WIILOAD=$WIILOAD (make run sends to this Wii)"
else
    note "WIILOAD not set" "for a real Wii over Wi-Fi: export WIILOAD=tcp:<your Wii's IP>"
fi

echo "Optional"
if command -v ffmpeg >/dev/null 2>&1; then
    ok "ffmpeg (guarconv music build converts the music with it)"
else
    note "ffmpeg not found" "for the game's music: sudo pacman -S ffmpeg"
fi

echo
if [ "$problems" -eq 0 ]; then
    echo "All set. Next: make dolphin   (or make run / make package for a real Wii)"
else
    echo "$problems problem(s) found. Fix them and run 'make doctor' again."
    exit 1
fi
