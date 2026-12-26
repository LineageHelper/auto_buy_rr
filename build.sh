#!/bin/sh
# Сборка: ./build.sh [номер_сборки] [владелец/репозиторий]
set -e
cd "$(dirname "$0")"
mkdir -p dist
x86_64-w64-mingw32-windres res/app.rc -O coff -o dist/app.res
x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -Wno-cast-function-type \
  -mwindows -static -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 \
  -DAPP_BUILD=${1:-0} -DAPP_REPO="\"${2:-}\"" \
  src/main.cpp dist/app.res -o dist/AutoBuy.exe \
  -lgdiplus -lgdi32 -lcomctl32 -lwinhttp -lbcrypt -lshell32 -ladvapi32 -luser32 -ldwmapi -luxtheme -lole32
x86_64-w64-mingw32-strip dist/AutoBuy.exe
rm dist/app.res
(cd dist && sha256sum AutoBuy.exe > AutoBuy.exe.sha256)
