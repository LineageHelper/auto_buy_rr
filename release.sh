#!/bin/sh
# Оформляет релиз. Запускается в GitHub Actions после build.sh.
set -e
cd "$(dirname "$0")"
N="$GITHUB_RUN_NUMBER"
zip -j "dist/AutoBuy-build-$N.zip" dist/AutoBuy.exe docs/ЧИТАЙ.txt
{
  echo "## ⚡ AutoBuy — сборка $N"
  echo
  echo "| Файл | Для чего |"
  echo "|---|---|"
  echo "| **AutoBuy.exe** | программа, просто запустить |"
  echo "| **AutoBuy-build-$N.zip** | программа и инструкция |"
  echo "| AutoBuy.exe.sha256 | проверка файла для авто-обновления |"
  echo
  echo "Уже установленная программа обновится сама."
  echo
  echo "### Что изменилось"
  git log -5 --pretty='- %s'
} > dist/notes.md
gh release create "build-$N" dist/AutoBuy.exe "dist/AutoBuy-build-$N.zip" dist/AutoBuy.exe.sha256 \
  --title "⚡ AutoBuy — сборка $N" --notes-file dist/notes.md --latest
