#!/bin/bash
# Build slopview.
#
#   ./build.sh            build bin/slopview (Linux)
#   ./build.sh run        build and run (it asks for a folder)
#   ./build.sh windows    build bin/slopview.exe, from Linux
#   ./build.sh all        both
#
# Linux: links the system raylib (pacman -S raylib, or one installed in /usr/local).
# Windows: needs mingw-w64 (apt install gcc-mingw-w64-x86-64, or pacman -S mingw-w64-gcc).
# raylib's official Windows build is downloaded once, into deps/.
set -e
cd "$(dirname "$0")"
mkdir -p bin

RAYLIB_WIN="raylib-5.5_win64_mingw-w64"
RAYLIB_WIN_URL="https://github.com/raysan5/raylib/releases/download/5.5/$RAYLIB_WIN.zip"
RAYLIB_WIN_SHA256="fe8feda1b92fc02826e2d19c631d648fd0563b93b144893fe18140e9fe4fb6fd"

FLAGS="-std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -g -O1"

build_linux()
{
	gcc $FLAGS src/*.c -o bin/slopview -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
	echo "Built bin/slopview"
}

build_windows()
{
	local cc=x86_64-w64-mingw32-gcc
	if ! command -v $cc >/dev/null; then
		echo "No $cc: apt install gcc-mingw-w64-x86-64 (or pacman -S mingw-w64-gcc)" >&2
		exit 1
	fi
	if [ ! -f "deps/$RAYLIB_WIN/lib/libraylib.a" ]; then
		echo "Downloading $RAYLIB_WIN"
		mkdir -p deps
		curl -fsSL -o deps/raylib.zip "$RAYLIB_WIN_URL"
		echo "$RAYLIB_WIN_SHA256  deps/raylib.zip" | sha256sum -c --quiet
		unzip -qo deps/raylib.zip -d deps
		rm deps/raylib.zip
	fi
	# -static: no dlls to carry along. -mwindows: no console window behind the app.
	# --wrap: no looking for gamepads, which can take 30 seconds (src/nogamepad.c)
	$cc $FLAGS -D__USE_MINGW_ANSI_STDIO=1 -isystem "deps/$RAYLIB_WIN/include" src/*.c -o bin/slopview.exe \
		-L"deps/$RAYLIB_WIN/lib" -static -mwindows \
		-Wl,--wrap=glfwJoystickPresent,--wrap=glfwSetJoystickCallback -lraylib -lopengl32 -lgdi32 -lwinmm
	echo "Built bin/slopview.exe"
}

case "${1:-linux}" in
	linux)   build_linux ;;
	run)     build_linux; ./bin/slopview ;;
	windows) build_windows ;;
	all)     build_linux; build_windows ;;
	*)       echo "usage: ./build.sh [linux | run | windows | all]" >&2; exit 1 ;;
esac
