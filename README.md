<div align="center">

<img src="docs/icon.png" width="96" alt="">

# AutoBuy

**Макросы для авто-закупа: запись действий, клики по картинкам, работа в трее.**

[![build](https://github.com/LineageHelper/auto_buy_rr/actions/workflows/build.yml/badge.svg)](https://github.com/LineageHelper/auto_buy_rr/actions/workflows/build.yml)
[![release](https://img.shields.io/github/v/release/LineageHelper/auto_buy_rr?label=%D0%B2%D0%B5%D1%80%D1%81%D0%B8%D1%8F&color=7c5cff)](https://github.com/LineageHelper/auto_buy_rr/releases/latest)
![windows](https://img.shields.io/badge/Windows-10%20%7C%2011-0078d4)

### [⬇ Скачать AutoBuy.exe](https://github.com/LineageHelper/auto_buy_rr/releases/latest/download/AutoBuy.exe)

<img src="docs/screenshot.png" width="760" alt="Окно AutoBuy">

</div>

## Возможности

- ⏺ Запись и повтор мыши и клавиатуры
- 🔍 Поиск картинки на экране и клик по ней
- ⚡ Свои горячие клавиши для каждого макроса, скорость до ×10
- 🌙 Тёмный интерфейс, работа в трее, автозапуск
- 🔄 Обновление при запуске и каждые 20 минут
- 📦 Один exe без установки

## Быстрый старт

1. Положите `AutoBuy.exe` в отдельную папку (не в Program Files) и запустите.
2. Нажмите **F9**, сделайте закуп, снова нажмите **F9**.
3. Назначьте клавишу запуска. **F8** останавливает макрос.

Крестик сворачивает программу в трей, выход — правой кнопкой по значку.

## Команды макроса

| Команда | Действие |
|---|---|
| `CLICK x y [L\|R\|M]` | клик |
| `MOVE x y` | переместить курсор |
| `WHEEL -120` | колесо мыши |
| `KEY ENTER` | нажать клавишу |
| `WAIT 500` | пауза, мс |
| `FINDCLICK img1.png 5000` | дождаться картинки и кликнуть |
| `WAITIMG img1.png 5000` | дождаться картинки |
| `IFIMG img1.png` … `ELSE` … `END` | если картинка есть |
| `IFNOIMG img1.png` … `END` | если картинки нет |
| `REPEAT 10` … `END` | повторить блок |
| `STOP` | остановить |

Картинки лежат в папке `images` и создаются кнопкой **Вырезать картинку**.
Если `FINDCLICK` не нашёл картинку, макрос останавливается и не кликает вслепую.

## Если не кликает в игре

Запустите программу от имени администратора, игру — в оконном или безрамочном режиме.

> ⚠️ Многие игры запрещают макросы. За них можно получить бан.

## Сборка

Каждый push в `main`, меняющий код, собирается в GitHub Actions и публикуется в Releases.
Локально (Linux, mingw-w64): `sh build.sh`
