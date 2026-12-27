# Опыты с клипами, ПЗС и титрами

[Результаты](../../docs/research/visual/README.md) · [LIPSTICK](../../docs/research/visual/lipstick.md) · [egobaby](../../docs/research/visual/egobaby.md) · [Источники](../../docs/sources/visual.md)

Собственные сигналы и тестовые изображения создаются на C17. Для проверки расчётов и построения графика нужны Python 3.10+ и NumPy. Для чтения видео и подготовки файлов просмотра нужны FFmpeg и ffprobe. В тестах клипы не используются. Команды ниже выполняются из корня проекта под Linux или macOS.

## Сборка и проверка

```sh
cmake -S . -B build/study -DCMAKE_BUILD_TYPE=Release -DDG_VIDEO_STUDY=ON -DDG_BUILD_CLI=OFF
cmake --build build/study
python3 experiments/video-study/check.py build/study --plot build/study/title-scope.svg
```

Для проверки через CTest вместе с основным прототипом включите DG_BUILD_CLI и DG_REFERENCE_TESTS по [инструкции](../../docs/prototype.md), оставьте DG_VIDEO_STUDY включённым. В такой сборке добавляется тест video_study. Для независимой проверки основного прототипа нужна ещё Pillow.

## OUTLAST

[Разбор клипа](../../docs/research/visual/outlast.md). Для повторения нужны Python 3.10+, NumPy, Pillow, FFmpeg и локальная видеодорожка официальной публикации 1310 × 1080, 24 кадра/с, 3 144 кадра, BT.709, 8 бит. Номера сцен и область измерения полосы заданы для этой версии. Укажите новый каталог вывода. Галерея занимает около 100 МиБ.

~~~sh
python3 experiments/video-study/outlast.py build/outlast/outlast.mp4 degraded-out/outlast-study
~~~

Откройте `index.html` в каталоге вывода. В «Сетке» выберите «Шаг в два кадра», затем перейдите в «Финал» и сравните группы строк. В `frames.csv` пустые значения означают, что замер для этого кадра не проводился. Скрипт не требует сборки движка. Путь к FFmpeg можно передать через `--ffmpeg`.

## Что меняют поля и декодер PAL

[Результаты измерений](../../docs/research/visual/vhs-fields.md). Для теста полос нужны CLI, Python с NumPy и Pillow и [исходный PNG Harry Munday, 1112 × 624](https://commons.wikimedia.org/wiki/File:DdD-SMPTE-Colour-Bar-PAL-VHS-SP_-_2021.png). Сохраните его в `build/study/bars.png`. В примере переменная `EXE` указывает на собранный CLI. Работайте в новом каталоге, поскольку генератор и зонд не перезаписывают сигналы.

```sh
cc -std=c17 -O2 -Iinclude -Isrc experiments/video-study/pal_probe.c src/pal625.c src/pal_pll.c src/frontend.c src/timebase.c -lm -o build/study/pal_probe
for variant in full headroom; do
  d=build/study/$variant
  flag=
  if [ "$variant" = headroom ]; then flag=--headroom; fi
  python3 experiments/video-study/pal_bars.py "$d" --generate $flag
  "$EXE" --pal03 video --input "$d/chart.rgb" --seed 72 --out "$d/pal"
  for profile in sp worn; do
    "$EXE" --pal03 video --input "$d/chart.rgb" --seed 72 --out "$d/$profile" --vhs "$profile" --tape-seed 702 --tracking-um 0 --chroma-2h --compensate --dropouts 0
    build/study/pal_probe "$d/$profile/playback.f32" "$d/$profile/luma.f32"
  done
  python3 experiments/video-study/pal_bars.py "$d" --reference build/study/bars.png > "$d/result.json"
done
```

Программа `pal_probe.c` читает внутреннее состояние приёмника непосредственно после декодирования строки. Для проверки она сохраняет пары из Y′ до матрицы и Y′, восстановленной из выданного RGB8, в единицах 0…255. Файл содержит float32 в порядке байт машины. Реализация PAL включена в единицу трансляции зонда, повторно линковать `pal.c` не нужно. Если пропустить компиляцию и запуск зонда, скрипт посчитает только видимые характеристики.

Для проверки показа на одном и том же файле `take.rgb` нужны сплетённые поля, RGB24 768 × 576, верхнее поле первое. Получить их из стопки полей штатной программы можно так.

```sh
ffmpeg -n -i fields.png -vf "untile=1x$((2*frames)),weave=first_field=top,scale=768:576:flags=area" -fps_mode passthrough -pix_fmt rgb24 -f rawvideo take.rgb
python3 experiments/video-study/fields.py take.rgb
ffmpeg -n -f rawvideo -pixel_format rgb24 -video_size 768x576 -framerate 25 -i take.rgb -vf "format=yuv444p,bwdif=mode=send_field:parity=tff:deint=all,format=yuv420p" -an -c:v libx264 -crf 14 fields50.mp4
```

В первой строке задайте переменную оболочки `frames` числом полных кадров. В опыте с Токио потоковый декодер совмещал поля на лету с площадным усреднением по горизонтали. Режим `fields.py --pan take.rgb` предназначен только для калибровочного движения влево на первых 49 кадрах. Алгоритм сравнивает нижнее поле с верхним, интерполированным на его сетку, по средней абсолютной разности для сдвигов от −11 до +11 пикселей. Парабола по трём точкам уточняет положение минимума. На смене плана, движущейся толпе или повторяющемся узоре такая оценка не описывает движение камеры.

## Карта глубины

Для относительной обратной глубины используем [Video Depth Anything](https://github.com/DepthAnything/Video-Depth-Anything) и [веса Small](https://huggingface.co/depth-anything/Video-Depth-Anything-Small). Поместите репозиторий модели в `build/depth/VDA`, а файл `video_depth_anything_vits.pth` в `build/depth`. Нужны PyTorch, torchvision, NumPy, OpenCV, einops, easydict и tqdm. Модель нужна только на этапе подготовки карты.

Пример для четырёх секунд одного плана при 25 кадрах/с и 768 × 576. Траектория переводит фокус от дальнего плана к ближнему с плавным началом и остановкой.

```sh
ffmpeg -n -i input.mp4 -an -vf fps=25:start_time=0,scale=768:576 -frames:v 100 -pix_fmt rgb24 -f rawvideo scene.rgb
python3 experiments/video-study/depth.py scene.rgb scene.d16 --size 768 576 --fps 25 --input-size 210 --repo build/depth/VDA --weights build/depth/video_depth_anything_vits.pth
python3 -c "import numpy as np; t=np.linspace(0,1,100); np.savetxt('focus.txt',1/(1/12+(10-1/12)*t*t*(3-2*t)))"
python3 app/render.py scene.rgb focus.mp4 --input-size 768 576 --input-fps 25 --depth scene.d16 --focus-track focus.txt --f-number 2 --vhs off --screen direct --sound mute --detail-h .45 --detail-v .22
```

По умолчанию расчёт идёт на CPU. На совместимой видеокарте доступен `--device cuda`. Для монтажа передайте номера первых кадров следующих планов через `--cuts 108 152 ...`, считая с нуля. Скрипт обрабатывает каждый интервал отдельно в памяти. Для каждого интервала он берёт общий диапазон между 1-м и 99-м процентилями по пространственной выборке всех кадров и растягивает его на 0…65535. Белое ближе. При `--input-size 210` на кадре 4∶3 сеть получает 280 × 210. Сохранённая карта билинейно увеличена до размеров источника. Для повторной настройки объектива достаточно сохранить RGB, карту и [траекторию фокуса](../../docs/prototype.md#глубина-резкости-и-перевод-фокуса).

## Мягкая маска контуров

Для прогрессивного RGB24 можно получить отдельную карту границ. Пример для исходника 768 × 576 при 25 кадрах/с. Сохраняйте частоту и размеры своего видео на всех этапах.

```sh
ffmpeg -n -i input.mp4 -an -vf fps=25:start_time=0 -pix_fmt rgb24 -f rawvideo input.rgb
python3 experiments/video-study/edges.py input.rgb mask.gray --size 768 576
ffmpeg -n -f rawvideo -pixel_format gray -video_size 768x576 -framerate 25 -i mask.gray -c:v ffv1 mask.mkv
```

На каждом кадре считаем Y′ по весам 0,299, 0,587 и 0,114. Оператор Собеля 3 × 3 даёт две производные. Делим их на четыре, чтобы на прямой границе длина вектора совпадала с перепадом кодовых значений. При силе границы до `--floor 10` маска чёрная, от `--ceiling 100` белая. Между порогами шкала линейная. Выход содержит по одному байту на пиксель, без заголовка. Пороги постоянны для всего клипа.

Маска показывает и надписи, и контуры предметов, и блики. По ней нельзя определить расстояние до предмета. Для анализа берите вход до PAL. На кадрах с чересстрочной развёрткой сначала разделите поля, иначе движение тоже даст сильные границы. [Контурная коррекция камеры](../../docs/prototype.md#контурная-коррекция-камеры) работает независимо от этой маски.

## Синтетические входы

```sh
build/study/spot > build/study/spot.pgm 2> build/study/spot.csv
ffmpeg -v error -i build/study/spot.pgm -frames:v 1 -y build/study/spot.png

build/study/title --pal > build/study/pal.rgb 2> build/study/probe.csv
ffmpeg -v error -f rawvideo -pixel_format rgb24 -video_size 1248x320 \
  -i build/study/pal.rgb -frames:v 1 -y build/study/title-pal.png

build/study/title > build/study/preview.rgb
ffmpeg -v error -f rawvideo -pixel_format rgb24 -video_size 624x320 -framerate 25 \
  -i build/study/preview.rgb -c:v libwebp_anim -loop 0 -quality 80 -y build/study/title.webp
```

- [spot.c](spot.c) даёт три окна с двумя источниками. В CSV записаны относительная освещённость, доля времени накопления, прямой сигнал до ограничения, засветка столбца и ограниченный пик. Все уровни нормированы на насыщение. Тест проверяет исходное отношение 0,001, отношение полос 4 ∶ 1, независимость утечки от времени накопления при одном освещении и симметрию по верхней и нижней строке.
- [title.c](title.c) без аргументов выдаёт 75 кадров RGB24. Сверху штрихи растут, снизу меняется свет. Последние пять кадров содержат только фон. Для WebP нужна сборка FFmpeg с libwebp_anim. Для просмотра в MP4 можно заменить параметры от `-c:v` до конца на `-c:v libx264 -pix_fmt yuv420p -y build/study/title.mp4`.
- [title.c](title.c) с `--pal` выдаёт один RGB24 с двумя результатами. Титр на 2,40 с добавлен до кодера вверху и после декодера внизу. В stderr записано напряжение выхода кодера на всей строке 80 при частоте 24 МГц. При позднем наложении здесь присутствует только фон.
- [check.py](check.py) проверяет в том числе длину строки, нулевую разность вне активных отсчётов 252–1499, уровень синхроимпульса, наличие опоры и среднеквадратичную разность в активном окне. Число 0,22878 В служит проверкой воспроизводимости этого примера. С реальным аппаратом модель здесь не сравнивалась.

## Измерения в двух копиях

Укажите пути к доступным вам файлам в переменных LIPSTICK и EGOBABY. Скрипты не загружают ролики и не меняют исходники. В расчётах использован FFmpeg n9.0.2, первый видеопоток, порядок показа, без пересчёта частоты, обрезки и масштабирования. У обеих копий H.264, yuv420p, BT.709, progressive, 25 кадров/с. Номер первого кадра 0. Пороговые значения относятся к RGB24 после преобразования FFmpeg. По ним нельзя восстановить сигнал датчика.

```sh
for video in "$LIPSTICK" "$EGOBABY"
do
  ffprobe -v error -select_streams v:0 -count_frames \
    -show_entries stream=codec_name,width,height,field_order,avg_frame_rate,pix_fmt,color_space,color_range,nb_read_frames "$video"
done
```

**LIPSTICK** — 720 × 480, 6 293 кадра. [measure.c](measure.c) читает поток без заголовка, размер и частота фиксированы. Сначала проверьте параметры, иначе границы кадров будут неверными. При совпадении длин нескольких светлых участков выбирается самый левый. Нулевой размер обозначает отсутствие участка длиной хотя бы два пикселя. Столбец rows показывает число строк с попаданием в пределах ±1 пикселя от прямой через два крайних центра.

```sh
ffmpeg -v error -i "$LIPSTICK" -map 0:v:0 -fps_mode passthrough -f rawvideo -pix_fmt rgb24 - |
  build/study/measure > build/study/lipstick.csv
awk -F, '$7>=3 && $7<=15 && $9>=3 && $9<=15 && $11>=3 && $11<=15 && ($10-$6)^2<=144' build/study/lipstick.csv
for start in 2600 5700 6000
do
  awk -F, -v first="$start" '$1>first && $1<first+100 {sum+=$5;n++} END {print first,n,sum/n}' build/study/lipstick.csv
done
```

Первая выборка возвращает кадры 608–612 и 3952. Вторая усредняет абсолютные изменения RGB8 по парам внутри каждой сотни кадров. Первое изменение относительно кадра вне окна исключено.

**egobaby** — 640 × 360, 3 974 кадра. [egobaby.py](egobaby.py) измеряет пять окон на кадрах 400–660. Считывание начинается с кадра 398 для вычисления двух предыдущих разностей. Считаются пиксели с минимумом трёх компонент ≥ 180, крайние координаты x включены. Окна заданы в BOXES, правый и нижний пределы в коде исключены.

```sh
python3 experiments/video-study/egobaby.py "$EGOBABY" > build/study/ego.csv
awk -F, '$1>=424 && $1<=457 {a+=$3;b+=$4;n++} END{print n,a/n,b/n}' build/study/ego.csv
awk -F, 'NR==1 || ($1>=447 && $1<=460) || ($1>=653 && $1<=656)' build/study/ego.csv
```

Для первой выборки должно получиться 34 позиции и средние 32,18 и 6,07. Вторая позволяет сопоставить расширение светлого штриха с общим отключением графики. Другой монтаж или транскодирование могут сдвинуть временные метки и изменить численные пороги.

Для статичной сетки с номерами и временем кадров можно передать `--sheet build/study/egobaby-frames.png` после имени видео. Нужны фильтры FFmpeg drawtext и tile, а также шрифт DejaVu Sans. Сетка содержит фрагменты исходного видео и остаётся в локальном каталоге сборки. Если файл с указанным именем уже существует, FFmpeg откажется его перезаписать.
