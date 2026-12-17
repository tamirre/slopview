#!/bin/bash
# Build slopview.
#
#   ./build.sh          build bin/slopview
#   ./build.sh run      build and run (on the models under the current folder)
#
# Links the system raylib (pacman -S raylib, or one installed in /usr/local).
set -e
cd "$(dirname "$0")"
mkdir -p bin
gcc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -g -O1 src/*.c -o bin/slopview -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
echo "Built bin/slopview"
if [ "$1" == "run" ]; then ./bin/slopview; fi
