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
