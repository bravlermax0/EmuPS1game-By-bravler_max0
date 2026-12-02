# EmuPS1game

Эмулятор Sony PlayStation 1 на C++ с использованием SDL2. Проект в ранней стадии разработки.

> ⚠️ **Важно (правовая информация).** Этот проект содержит только оригинальный код эмулятора.
> В репозитории и в дистрибутивах **нет и не будет** BIOS-файлов консоли и образов игр (ISO/BIN/CUE/CHD).
> Для работы эмулятора используйте **собственный дамп BIOS** с вашей консоли и **ваши собственные** копии игр.

## Возможности (план)

- [ ] Интерпретатор CPU MIPS R3000A
- [ ] GPU: растеризация, VRAM
- [ ] DMA и таймеры
- [ ] CD-ROM: чтение образов игр (собственные дампы)
- [ ] GTE (3D-геометрия) и MDEC (FMV-видео)
- [ ] SPU (звук) и контроллеры
- [ ] JIT-рекомпилятор для ускорения
- [ ] Сохранения состояний (save states)

## Сборка

### Windows (MSVC + vcpkg)

```bat
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake
cmake --build build --config Release
```

### Linux

```sh
sudo apt install build-essential cmake libsdl2-dev
cmake -S . -B build
cmake --build build
./build/EmuPS1game
```

## Дорожная карта

| Этап | Результат |
|---|---|
| 0. Каркас | Окно SDL2, система сборки, CI — ✅ текущий этап |
| 1. CPU | Выполнение инструкций MIPS, старт BIOS |
| 2. GPU | Логотип PlayStation при загрузке BIOS |
| 3. CD-ROM | Запуск игр (меню, картинка) |
| 4. GTE/MDEC | Корректное 3D и видео |
| 5. SPU/ввод | Играбельная версия |

## Лицензия

MIT — см. [LICENSE](LICENSE).
