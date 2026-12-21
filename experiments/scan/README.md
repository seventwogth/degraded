# Снимок на аудиокассете

[Этап 5](../../docs/research/cross/README.md) · [Исследование SSTV-01](../../docs/research/cross/sstv.md) · [Магнитная запись](../tape/magnetic.md) · [C API](../../include/degraded/scan.h)

Один и тот же WAV можно принять с поправкой только времени, только частоты, обеих величин или без поправок. Приёмник ищет разметку в звуке. Для демонстрации взяли первый кадр с [магнитофоном D–72](../studio/README.md). Свою фотографию можно передать через `--image photo.jpg`. Изображение обрезается по центру под размер растра.

## Галерея

После [сборки](../../README.md#собрать-движок) нужны Python 3.10+, NumPy и Pillow из [списка зависимостей](../pal/requirements.txt). Из корня проекта выполните одну из команд. Для повторного запуска укажите новую папку через `--out`.

~~~sh
python3 experiments/scan/study.py ./build/degraded_scan ./build/degraded_tape
python3 experiments/scan/study.py ./build/degraded_scan ./build/degraded_tape --chart
python3 experiments/scan/study.py ./build/degraded_scan ./build/degraded_tape --mode m1
~~~

| Режим | Где открыть | Время звука до записи | Размер образа кассеты |
| --- | --- | ---: | ---: |
| Учебный серый 160 × 120 | `degraded-out/scan-gray/index.html` | 21,33 с | 205 МБ |
| Таблица с проверками | `degraded-out/scan-chart/index.html` | 21,33 с | 205 МБ |
| Цветной SSTV Martin M1, 320 × 256 | `degraded-out/scan-m1/index.html` | 115,20 с | 1,11 ГБ |

В браузере откройте локальный HTML рядом с WAV и PNG. При прослушивании начните с тихого звука. Видна текущая строка приёмника. Файлы можно переносить вместе, для просмотра образ `.dgt` не нужен.

1. Выберите «+1 %». Отключите поправку частоты. На широкой серой полосе таблицы видно прибавку около шести уровней из 255. Затем отключите поправку времени и проследите, как съезжают края.
2. Сравните «+1 % и детонация» с «Повреждения». Записанные на ленту два ослабления и участок стирания показаны в шкале длины. Приёмник относит к потерям слабые и недоступные компонентные отсчёты. В M1 на один пиксель приходится три таких отсчёта.
3. Выберите «Другая дека». Та же повреждённая кассета загружена из файла и воспроизведена с постоянной скоростью. На серой таблице строка 66 потеряна на обеих деках. Нумерация начинается с нуля.

## Сохранить WAV или принять чужую запись

Для этих команд образ ленты не нужен. Вход приёмника — несжатый моно WAV PCM16, 48 кГц. Указывайте новые имена файлов.

~~~sh
python3 experiments/scan/scan.py ./build/degraded_scan m1 encode photo.jpg martin.wav
python3 experiments/scan/scan.py ./build/degraded_scan m1 decode martin.wav received.png
python3 experiments/scan/scan.py ./build/degraded_scan gray decode degraded-out/scan-gray/fast.wav time.png --correction time --window 81
~~~

Варианты `--correction` — `none`, `tone`, `time` и `both` по умолчанию. Длина окна оценки частоты `--window` задаётся нечётным числом от 65 до 145 отсчётов. Разметка всегда использует окно 81. Нужен заголовок выбранного режима, для M1 с верным кодом VIS и чётностью. Старт может быть смещён в файле. Декодер рассчитан на один кадр за запуск.

Для обработки на C17 без Python используйте RGB24 без заголовка и моно float32 little-endian при 48 кГц. После создания галереи можно отдельно проверить повтор чтения повреждённой кассеты.

~~~sh
./build/degraded_tape --load degraded-out/scan-gray/damaged.dgt --play repeat.f32 48.10125 .65 .8 .15 7.58 --amp-noise 22 .002
./build/degraded_scan gray decode repeat.f32 repeat.rgb both 81 > repeat.csv
./build/degraded_scan gray encode repeat.rgb next.f32
~~~

Повтор начинается с нулевой фазы привода. В опыте float32 сверяется побитово до округления в PCM16. Приёмник галереи читает уже округлённый WAV.

## Что остаётся после опыта

* `source.png`, `direct.wav`, пять WAV после ленты, по четыре пары PNG и CSV для каждого WAV. В CSV указаны строка, позиция конца импульса в отсчётах приёма, признак обнаружения, оценка отношения скоростей и число потерянных компонент.
* `damaged.dgt` хранит состояние материала. В `marks.json` поля `drop` и `patch` задают центр и полную ширину в мм, затем глубину. У `erase` указаны начало и длина в мм, пик поля и число циклов.
* `measurements.json` содержит метрики, восстановленные границы и размеры. В `timing.csv` отдельный расчёт по параметрам привода сравнивает положения найденных и интерполированных границ с местом записи.
* При `--chart` добавляются `levels.json`, `windows.csv`, два контрольных WAV и результаты их декодирования. В `offset.wav` все частоты подняты на 19 Гц при прежней длительности, в `noise.wav` добавлен фиксированный шум.

[Тест C17](../../tests/scan.c) работает и без программы командной строки. При сборке с `-DDG_REFERENCE_TESTS=ON` тест `scan_reference` выполняет полный серый опыт во временной папке. Запуск только этих проверок из корня проекта — `(cd build && ctest -R '^scan' --output-on-failure)`.

## Обмен с другими программами

Эта проверка выполняется отдельно. Взяли Python 3.11, [pySSTV 0.5.10](https://pypi.org/project/pySSTV/0.5.10/) и [colaclanth/sstv](https://github.com/colaclanth/sstv/tree/3e556eee8ad4c4425799cb652bac26ee58f8e113). Сценарий отключает только печать прогресса сторонней программы, которой нужен терминал. Кодирование и приём работают без модификаций.

~~~sh
python3.11 -m venv build/scan-env
build/scan-env/bin/python -m pip install pySSTV==0.5.10 numpy==1.26.4 Pillow==13.0.0 scipy==1.17.1 soundfile==0.14.0
git clone https://github.com/colaclanth/sstv.git build/scan-sstv
git -C build/scan-sstv checkout 3e556eee8ad4c4425799cb652bac26ee58f8e113
PYTHONPATH=build/scan-sstv build/scan-env/bin/python experiments/scan/interop.py ./build/degraded_scan degraded-out/scan-interop
~~~

В папке будут таблица, два WAV, четыре реконструкции и журналы нашего приёмника. Сначала сравните две картинки одного приёмника от разных передатчиков. Затем поменяйте приёмник при одном WAV. [Результаты и границы проверки](../../docs/research/cross/sstv.md#5-обмен-с-независимыми-программами).
