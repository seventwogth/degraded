# PAL-03. Сравнение полей и способов вывода

[Разбор сигналов и результатов](../../docs/research/television/pal-03.md) · [Инструкция к приёмнику](../../docs/prototype.md) · [Вход камеры](../../docs/research/camera/fields.md)

## Галерея без сети

Из корня проекта после сборки запустите команду с Python 3.10 или новее. Для сборки галереи достаточно стандартной библиотеки Python и готовой программы `degraded`.

```sh
python3 experiments/pal-fields/gallery.py ./build/degraded
```

Откройте `degraded-out/pal03/index.html`. HTML содержит все изображения и работает после переноса в другую папку. В соседних папках остаются сигналы, таблицы и изображения. Чтобы сохранить прошлый прогон, задайте новую папку через `--out`.

1. Сравните 50i и 25p на белой диагонали. Нажатие на картинку переносит лупу в выбранное место.
2. Сократите выдержку с 40 до 10 мс. Изменилась только длительность интегрирования света. Для каждой короткой выдержки заново читаем тот же `cvbs.f32`.
3. Переключите вывод между четырьмя уровнями, Bayer, Floyd–Steinberg и ASCII. Сравните градиент над решёткой.

При наличии PNG из [опыта на Синдзюку](../../docs/research/camera/README.md) можно добавить третий источник. Ключ `--shinjuku` предназначен для [конкретного снимка Basile Morin](https://commons.wikimedia.org/wiki/File:Green_and_yellow_taxi_at_night_in_Yasukuni-dori_Avenue,_Shinjuku,_Tokyo.jpg) и добавляет атрибуцию [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) для него и обработанных вариантов. Для произвольного изображения используйте `--pal03 image` в самом рендере.

```sh
python3 experiments/pal-fields/gallery.py ./build/degraded --shinjuku degraded-out/shinjuku/input.png
```

## Независимые расчёты

Для следующих команд нужны [NumPy и Pillow](../pal/requirements.txt). Первая проверяет примеры из исследований [питания](../../docs/research/electronics/supply.md) и [камер](../../docs/research/camera/fields.md). Вторая строит чёрный сигнал по импульсам и маскам, проверяет приёмник и сравнивает два режима движения. Дополнительный режим `study.py --edge direct.png playback.png` принимает пару выровненных фрагментов границы по методике из статьи о камерах.

```sh
python3 experiments/pal-fields/study.py
python3 tests/fields.py ./build/degraded
```
