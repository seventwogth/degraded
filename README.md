# Degraded

**Degraded — проект модульного движка для моделирования полного тракта изображения и звука.** В нём можно будет собрать цепочку виртуальных устройств и проследить, как сигнал формируется, записывается, передаётся и воспроизводится. У каждого устройства сначала проверяем штатную работу, затем исследуем искажения.

Колебания скорости ленты меняют высоту звука. В телевизоре декодер может превратить мелкую серую решётку в цветной узор. Задача Degraded — воспроизвести причины таких эффектов, чтобы ими можно было управлять и измерять результат в любой точке цепочки.

**Работает первый прототип на C17.** Изображение, видео или линейный свет из 3D-сцены можно пропустить через виртуальную камеру, PAL, VHS и кинескоп. Приёмник сам находит строки, распознаёт поля 625/50 и определяет фазу цветовой опоры.

[Инструкция к прототипу](docs/prototype.md) · [Как устроен проект](docs/engine.md) · [План разработки](docs/plan.md) · [Карта исследований](docs/research/README.md) · [Библиотека источников](docs/sources/README.md)

**[План работ и статус задач](docs/roadmap.md)** объединяет два направления. Для [PAL 625/50 и VHS SP](docs/pal-vhs.md) проверяем полноту записи, точность синхронизации и компенсацию выпадений. Для [студии видеосинтеза](docs/synthesis.md) развиваем генераторы и обратные связи. Расширение каталога аппаратов пока отложено.

Уже можно [расстроить часы и наблюдать захват трёх ФАПЧ](docs/prototype.md#независимые-часы-и-строчная-фапч) или [смешать два независимых PAL-сигнала](docs/prototype.md#микшер-двух-независимых-сигналов-pal).

Готовые решения собраны в [modules](modules/README.md). [PAL Shinjuku](modules/pal/README.md) обрабатывает фотографии и видео в восьми режимах.

## Собрать движок

Для Linux или macOS нужны компилятор C17, CMake 3.16 или новее и libpng 1.6 с заголовками. Выполните из корня проекта.

~~~sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
(cd build && ctest --output-on-failure)
~~~

## Нарисовать контур стереосигналом

В [XY-01](experiments/xy/README.md) левый канал WAV управляет горизонтальным отклонением луча, правый — вертикальным. Сравните равномерный обход с замедлением и остановкой на 2 мс. Для галереи нужны Python 3.10+, NumPy, Pillow и около 250 МиБ свободного места.

~~~sh
python3 experiments/xy/study.py ./build/degraded_xy
~~~

Откройте `degraded-out/xy/index.html`. Нажмите «Проход луча», затем выберите точку на графике, чтобы найти её на контуре. [Измерения](docs/research/cross/xy.md) показывают, как выровнять яркость в поворотах. Для 12-секундного этюда со звуком добавьте `--movie`. Понадобятся FFmpeg с libx264 и AAC и около 1,3 ГиБ временного места.

## Передать портрет через два диска Нипкова

[DISC-01](experiments/nipkow/README.md) передаёт портрет с развёрткой в 30 вертикальных проходов за оборот. Один сигнал можно принять на скорости 749, 750 и 751 об/мин или с постоянной ошибкой фазы. Нужны Python 3.10+, NumPy, Pillow и около 200 МиБ.

~~~sh
python3 experiments/nipkow/study.py ./build/degraded_nipkow
~~~

Откройте `degraded-out/nipkow/index.html`. Запустите воспроизведение, переключитесь на белое поле и проследите [движение границы](docs/research/television/nipkow.md). Внизу страницы можно выбрать один отсчёт фотодатчика и увидеть положение отверстия на каждом диске. Для обзорного MP4 добавьте `--movie` при наличии FFmpeg с libx264.

## Сравнить 50 поколений ксерокопий

[PRINT-01](experiments/copier/README.md) печатает 50 копий друг с друга и ещё 50 с одного оригинала. Нужны Python 3.10+, NumPy, Pillow и около 410 МиБ для нового каталога результатов.

~~~sh
python3 experiments/copier/study.py ./build/degraded_copier
~~~

Откройте `degraded-out/copier/index.html`, выберите поколение и передвиньте границу между отпечатками. Можно [заменить фотографию](experiments/copier/README.md#повторить) и посмотреть, [как пропадают полутона и меняется толщина линий](docs/research/cross/copier.md).

## Замкнуть петлю и услышать результат

Пропустите 72 секунды своего видео со звуком через камеру, PAL, VHS, кинескоп и оптическую обратную связь. Нужны Python 3.10+, NumPy, FFmpeg с libx264 и AAC, ffprobe и около 10 ГБ свободного места. В ролике будут яркие вспышки, сильные помехи и эхо.

~~~sh
python3 app/render.py input.mp4 degraded-out/show.mp4 --showcase --seconds 72 --seed 72
~~~

[Карта эпизодов и опыт с меткой](docs/research/cross/feedback.md) · [Настройка поворота, задержки, усиления и звука](docs/prototype.md#обратная-связь-и-звук)

## Передать картинку через аудиокассету

В [SSTV-01](docs/research/cross/sstv.md) яркость меняет частоту звука. Запишите картинку, повредите ленту и сравните две деки. Нужны Python 3.10+, NumPy и Pillow.

~~~sh
python3 experiments/scan/study.py ./build/degraded_scan ./build/degraded_tape
~~~

Откройте `degraded-out/scan-gray/index.html`. Включите «+1 %» и по очереди отключите поправки частоты и времени. В [инструкции](experiments/scan/README.md) есть цветной Martin M1, свой снимок и приём из WAV.

В [галерее FX-01](experiments/scan/pedals.md) можно передать снимок напряжением и частотой, подмешать эхо или сильный шум и рассмотреть помехи даже при потере синхронизации. [Сопоставление с измерениями на диодах и BOSS DS-1](docs/research/cross/pedals.md).

## Послушать одну ленту на двух деках

В [TAPE-03](experiments/tape/README.md) скорость записи и скорость чтения меняются независимо. Для сравнения нужны Python 3.10+ и NumPy.

~~~sh
python3 experiments/tape/study.py ./build/degraded_tape
~~~

Откройте `degraded-out/tape/index.html` и переключайте деки на длинной ноте. На деке Б высота звука растёт, а выпадение слышно на 30 мс раньше. Повреждение остаётся на том же участке ленты. В этом опыте изолированы протяжка и повреждение ленты.

## Сравнить головки

В [TAPE-02](experiments/tape/heads.md) можно послушать, как меняют звук зазор головки, её отрыв от ленты и ошибка азимута. Для этого опыта нужны те же Python и NumPy.

~~~sh
python3 experiments/tape/heads.py ./build/degraded_tape
~~~

Откройте `degraded-out/heads/index.html`. Сравните «Азимут» и «Малый отрыв». На 10 кГц потери почти совпадают, а на 15 кГц различаются на 3 дБ. В страницу встроены шесть вариантов одной записи и измерения на пяти частотах.

## Стереть часть записи и записать поверх

В [TAPE-01](experiments/tape/magnetic.md) у каждого участка ленты своя магнитная история. Сравните две степени стирания в `degraded-out/magnetic/index.html`. Прислушайтесь к четырём нисходящим нотам старой мелодии. В [примере перезаписи](experiments/tape/magnetic.md#переставить-кассету-в-другую-деку) можно сохранить кассету в файл, открыть в новом процессе и заменить четверть секунды.

~~~sh
python3 experiments/tape/magnetic.py ./build/degraded_tape
~~~

## Услышать работу шумоподавления

В [TAPE-04](experiments/tape/noise.md) отрыв головки ослабляет высокие частоты. Когда детектор слышит ослабленную посылку, меняется и громкость нижней ноты. Сравните «До декодера» и «После декодера» в `degraded-out/noise/index.html`.

~~~sh
python3 experiments/tape/noise.py ./build/degraded_tape
~~~

## Снять ролик

Для [общего запуска](docs/prototype.md#от-исходника-до-экрана) нужны Python 3.10+, NumPy, FFmpeg с libx264 и ffprobe. По умолчанию включены камера, PAL, кассета SP и кинескоп. Каждые 20 мс получается новый кадр экрана с учётом послесвечения. Для первого опыта возьмите короткий фрагмент. Пока движок хранит весь сигнал в памяти.

~~~sh
python3 app/render.py input.mp4 degraded-out/result.mp4 --seconds 4
python3 app/render.py input.mp4 degraded-out/take.mp4 --seconds 4 --degrade
python3 app/render.py input.mp4 degraded-out/random.mp4 --seconds 4 --randomize --seed 72
python3 app/render.py photo.jpg degraded-out/photo.png --vhs worn
python3 app/render.py scene.exr degraded-out/scene.png --vhs off
~~~

По умолчанию кадр проходит через сетку **1248 × 256**, как в первых [прогонах Синдзюку](docs/research/camera/README.md). В центре каждой ячейки берём один билинейный отсчёт без усреднения по площади. Так сохраняются ступеньки на диагоналях и мелкие детали, которые PAL может принять за цвет.

`--degrade` добавляет шум ПЗС, медленный дрейф усиления и цвета, шлейф движения. Для новой камеры и кассеты на каждый запуск выберите `--randomize`. Оба режима сохраняют 256 строк и печатают номер дубля. С ним можно [повторить съёмку](docs/prototype.md#детализация-и-случайные-дубли). Чтобы подать исходную сетку прямо в объектив, укажите `--source-height 0`.

Чтобы посмотреть выход декодера, добавьте `--screen direct`. Ключ `--camera off` отключает пересъёмку, `--vhs off` обходит кассету. [Рендер в Cycles](experiments/studio/README.md) можно подать напрямую через `studio.f32` с соседним `studio.json`.

## Запустить приёмник

Для проверки сигнала достаточно собранной программы.

~~~sh
./build/degraded
./build/degraded --drop-burst 48 12 --out degraded-out/drop
~~~

Сравните `degraded-out/decoded.png` и `degraded-out/drop/decoded.png`. Во втором запуске кодер убрал 12 опорных пакетов, сохранив цвет в активной части каждой строки.

![Серая полоса на месте пропуска опорных пакетов](docs/research/television/pal-02-drop.png)

Серая полоса занимает **13 строк**. Когда опора возвращается, приёмник ждёт второй пакет, чтобы определить знак PAL. В `lines.csv` видно, на какой строке вернулся цвет, а в `scope.svg` можно сравнить напряжения на входах декодера и выделителя синхронизации.

В [опытах PAL-02 и RC-01](docs/research/television/pal-02.md) показано, как меняется изображение при замене одного конденсатора. В [инструкции](docs/prototype.md) есть команды для своего PNG, повторного чтения записи и проверки по NumPy.

## Восемь полей и съёмка кинескопа

Пока луч рисует два поля, белая диагональ успевает сдвинуться. В [PAL-03](docs/research/television/pal-03.md) можно изменить частоту обновления сцены, выдержку и затухание люминофора.

| Обновление через 20 мс | Оба поля из одного кадра |
| --- | --- |
| [![Движение между полями](docs/research/television/pal-03-50i.png)](docs/research/television/pal-03-50i.png) | [![Одно положение диагонали](docs/research/television/pal-03-25p.png)](docs/research/television/pal-03-25p.png) |

После сборки запустите один опыт или [соберите галерею](experiments/pal-fields/README.md) для сравнения в браузере.

```sh
./build/degraded --pal03 50i --display --out degraded-out/motion
python3 experiments/pal-fields/gallery.py ./build/degraded
```

Откройте `degraded-out/pal03/index.html`. В галерее три выдержки, квантование, Bayer, Floyd–Steinberg и ASCII. [Инструкция к PAL-03](docs/prototype.md#pal-03) описывает свой PNG и повторное чтение записи.

## Сцена перед объективом

Режим [`--lens`](docs/research/camera/scene.md) снимает плоскую светящуюся сцену через виртуальный объектив 4,1 мм. Можно менять фокусировку, диафрагму и выдержку, подавать линейный свет с яркостью выше белого и экспонировать каждое поле PAL отдельно.

~~~sh
./build/degraded --pal03 image --image input.png --lens --focus-m 3 --f-number 2 --out degraded-out/lens
python3 experiments/vhs/gallery.py ./build/degraded --video input.mp4 --lens-test --frames 8
~~~

Для галереи нужны Python 3.10+, NumPy, FFmpeg с libvpx-vp9 и ffprobe. В `degraded-out/scene/index.html` сравните прямой вход на ПЗС с результатом съёмки через объектив.

### Съёмка трёхмерной сцены

В [опыте с катушечным магнитофоном](experiments/studio/README.md) Cycles рассчитывает 50 экспозиций в секунду с учётом глубины резкости и движения. Режим `--lens --linear-rgb --projected` передаёт линейный свет на ПЗС через модель рассеяния. Две записи PAL показывают, что меняется, если ограничить яркость до съёмки. Для независимой проверки использована сцена с двумя лампами из трассировщика `cvs_itmo/lab4`.

## Одна VHS-кассета на двух аппаратах

Сохраните наклонные дорожки в `.dgv` и прочитайте их при другом трекинге. При втором запуске исходный сигнал уже не нужен. Используйте новый путь для кассеты.

~~~sh
mkdir -p degraded-out
./build/degraded --pal03 50i --vhs-save degraded-out/master.dgv --out degraded-out/write
./build/degraded --pal03 tape --input degraded-out/master.dgv --tracking-um 23.52 --out degraded-out/read
~~~

Для [частичной перезаписи](experiments/vhs/overwrite.md) используйте `--vhs-erase` и `--vhs-write` с загруженным образом. В опыте ниже поверх солнца записываем две стрелки. Нужны Python 3.10+ и NumPy.

~~~sh
python3 experiments/vhs/overwrite.py ./build/degraded
~~~

Откройте `degraded-out/overwrite/index.html`. Сравните стирание 0,7 и 1,1 на двух аппаратах. Переключитесь на соседнее поле, чтобы увидеть, куда проникает сигнал со старой записи.

Чтобы увидеть [наводку с соседней дорожки](experiments/vhs/crosstalk.md), запустите `python3 experiments/vhs/crosstalk.py ./build/degraded` с NumPy. Откройте `degraded-out/crosstalk/index.html` и сравните две кассеты. Первое поле у обеих серое. При смещении на +23,52 мкм в одном из них проступают полосы со второй дорожки.

Для подавления цветовой наводки при воспроизведении добавьте `--chroma-2h`. В [опыте с задержкой на две строки](experiments/vhs/comb.md) сравниваем полосы и диагональную границу. Понадобятся NumPy и Pillow.

~~~sh
python3 experiments/vhs/comb.py ./build/degraded
~~~

Откройте `degraded-out/comb/index.html`. Сравните остаток помехи вдали от диагонали и в центре перехода на графике.

Чтобы увидеть [потерю полезного цвета](experiments/vhs/detail.md) при точном трекинге, запустите `python3 experiments/vhs/detail.py ./build/degraded`. В `degraded-out/detail/index.html` сравните полосы с периодом четыре и две строки поля. Затем выберите «Одна линия» и найдите её второй след.

В [опыте с наклонными дорожками](experiments/vhs/README.md#геометрия-дорожек-pal-sp) головки двух аппаратов проходят через один и тот же участок ленты. Положение пятна зафиксировано в миллиметрах. На втором аппарате головка смещена на 23,52 мкм.

~~~sh
python3 experiments/vhs/geometry.py ./build/degraded
~~~

Откройте `degraded-out/geometry/index.html`. Сравните второе поле на обоих аппаратах. Переключитесь на целую ленту, чтобы увидеть, какая часть шума осталась.

## Затёртая кассета и срыв трекинга

Для сравнения одного сигнала до и после [модели воспроизведения VHS](experiments/vhs/README.md) выберите `sp`, `worn` или `tracking`. Добавьте `--compensate`, чтобы увидеть замещение выпавших участков. Для своего PNG можно отдельно включить засветку ПЗС до записи.

```sh
./build/degraded --pal03 50i --vhs worn --display --out degraded-out/worn
./build/degraded --pal03 50i --vhs tracking --display --out degraded-out/tracking
```

В [галерее](experiments/vhs/README.md#галерея-в-движении) можно на одном кадре сравнить чистый PAL, камеру с автоэкспозицией, затёртую кассету и срыв трекинга. Для шести секунд своего видео нужны Python 3.10+, FFmpeg с libvpx-vp9 и ffprobe.

```sh
python3 experiments/vhs/gallery.py ./build/degraded --video input.mp4 --frames 150 --out degraded-out/vhs-video
```

Откройте `degraded-out/vhs-video/index.html`. Слева выберите «Камера без VHS», справа — «ПЗС + затёртая кассета». Так виден вклад записи при одинаковой реакции камеры на свет.

Чтобы [проверить вход камеры](experiments/vhs/README.md#ранний-вход-камеры) без VHS, добавьте `--camera-test` и выберите отдельную папку через `--out`. Опыт требует NumPy. Для фотографии используйте `./build/degraded --pal03 image --image input.png --camcorder --out degraded-out/photo-camera`.

## Один сигнал, два изображения

В эксперименте **PAL-01** кодер превращает [тестовую таблицу](docs/research/television/source.png) в композитный видеосигнал PAL. В нижней половине таблицы — серая решётка, штрихи которой становятся всё тоньше. Два декодера читают одну и ту же запись.

| Цветность по одной строке | Цветность по соседним строкам |
| --- | --- |
| [![Справа на серой решётке видны радужные полосы](docs/research/television/single.png)](docs/research/television/single.png) | [![Решётка снова серая, на границе с полосами видна тонкая цветная кромка](docs/research/television/comb.png)](docs/research/television/comb.png) |

Там, где штрихи расположены особенно плотно, первый декодер принимает часть изменений яркости за цвет. Второй использует сходство соседних строк. На этой решётке он снизил среднеквадратичную величину ложной цветности **примерно в 99 раз**, но при такой обработке может исчезнуть настоящая цветная деталь высотой в одну строку.

Опыт охватывает фрагмент из 256 строк. Границы строк известны декодеру заранее. Полная временная сетка реализована в PAL-03. Проверка на реальном приёмнике ещё впереди.

[Разбор эксперимента и измерения](docs/research/television/pal.md) · [Осциллограмма и спектр](docs/research/television/scope.svg) · [Исходный код](experiments/pal/pal.py)

## Запустить независимый эксперимент PAL-01

Для запуска в Linux или macOS понадобится Python 3.10 или новее. Выполните команды из корня репозитория.

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r experiments/pal/requirements.txt
.venv/bin/python -m unittest discover -s experiments/pal -v
.venv/bin/python experiments/pal/pal.py
```

Откройте `pal-out/single.png` и `pal-out/comb.png` и сравните их с `pal-out/source.png`. В `scope.svg` можно рассмотреть первую строку сигнала, а в `cvbs.f32` сохранена сама запись. Повторный запуск перезапишет одноимённые файлы.

Теперь добавьте эхо с задержкой 1 мкс и амплитудой 20% от исходной. Результаты попадут в отдельную папку.

```sh
.venv/bin/python experiments/pal/pal.py --echo 0.2 --out pal-out/echo
```

Сравните границы цветных полос до и после добавления эха. В терминале `RGB RMSE` показывает среднеквадратичную ошибку восстановления изображения. В [инструкции к PAL-01](experiments/pal/README.md) описано, как подать собственное изображение и прочитать файл сигнала.

## Как будет устроен движок

Рассмотрим путь фильма от киноплёнки до домашнего телевизора.

```text
Киноплёнка → телекино → кодер PAL → запись на VHS → воспроизведение → телевизор
```

- **Носитель и аппарат хранят своё состояние отдельно.** После перемотки повреждённый участок ленты снова вызовет выпадение сигнала в том же месте. Если переставить кассету в другой аппарат, на воспроизведение повлияет настройка его головок.
- **У всех устройств общее время.** Скорость ленты, фаза сигнала и послесвечение экрана продолжают меняться между кадрами. Выдержка виртуальной камеры определит, какую часть свечения она успеет записать.
- **Каждый этап можно будет проверить.** Сохранив исходник, настройки и состояние устройств, можно повторить сцену, заменить одно звено и сравнить изображение, звук или осциллограмму.

В [художественных экспериментах](docs/engine.md#gallery) можно записать картинку на аудиокассету и восстановить её с повреждённой ленты или направить камеру на кинескоп и вернуть сигнал с камеры на тот же экран. У [виртуального копира](docs/engine.md#print) можно сравнить повторное чтение одного листа с цепочкой отпечатков. В планах также [сжатие и сбои цифрового видео](docs/engine.md#digital).

Основной язык движка — **C (C17)**. На нём написаны [сигнальное ядро](include/degraded/signal.h) и [первый видеотракт](include/degraded/pal.h). Физические модели устройств будем развивать вплоть до отдельных электронных компонентов. **Python и NumPy** используем для независимых расчётов и проверки моделей. В [сравнении реализаций фильтра PAL-01](experiments/pal-fir/README.md) приведены код, условия замера и результаты.

## Что уже исследовано

| Тема | Материалы |
| --- | --- |
| Время полей и прогрев | [Движение и считывание ПЗС](docs/research/camera/fields.md) · [Прогрев, износ и фон на видеовыходе](docs/research/electronics/supply.md) |
| Схемы видеокамер | [Panasonic WV-3110 на видиконе](docs/research/camera/wv-3110.md) · [Sony Handycam и Panasonic VHS-C на ПЗС](docs/research/camera/camcorders.md) |
| Камера, лента и экран | [Разметка Синдзюку](docs/research/camera/README.md) · [Объектив](docs/research/camera/optics.md) · [Видикон и цветная ПЗС](docs/research/camera/sensors.md) · [Резкость VHS](docs/research/magnetic/vhs-detail.md) · [Муар на ЭЛТ](docs/research/crt/beam.md#5-когда-решётка-экрана-создаёт-новую-деталь) |
| [Художественная съёмка на VHS и цифровой компакт](docs/research/visual/README.md) | [Блики и полосы в LIPSTICK](docs/research/visual/lipstick.md) · [Появление букв в egobaby](docs/research/visual/egobaby.md) · [Опыты с ПЗС и титром в сигнале PAL](experiments/video-study/README.md) |
| Аналоговое телевидение | [Сравнение NTSC, PAL и SECAM](docs/research/television/comparison.md) · [Синхронизация и цвет](docs/research/devices/sync-and-colour.md) · [Атлас видеоартефактов](docs/artifacts/video/atlas.md) |
| Аналоговая электроника и камеры | [Нагрузка и цвет в видеотракте](docs/research/electronics/video.md) · [Плюмбикон и ПЗС](docs/research/electronics/cameras.md) · [Модели компонентов и SPICE](docs/research/electronics/models.md) |
| От ленты до экрана 2УСЦТ | [Скачок фазы при смене головок](docs/research/magnetic/time-base.md) · [Две петли развёртки](docs/research/electronics/line-sync.md) · [Фильтр АРУ](docs/research/electronics/gain.md) |
| Видеокассеты | [Как VHS записывает цвет](docs/research/magnetic/colour-recording.md) · [Воспроизведение и трекинг](docs/research/magnetic/vhs-playback.md) · [Две фонограммы VHS](docs/research/magnetic/vhs-audio.md) |
| Магнитная запись и звук | [Намагничивание ленты](docs/research/magnetic/recording.md) · [Головки](docs/research/magnetic/heads.md) · [Детонация и износ](docs/research/magnetic/transport.md) · [Шумоподавление](docs/research/magnetic/noise.md) · [Атлас звуковых дефектов](docs/artifacts/audio/atlas.md) |
| Кинескопы | [Приёмники 2УСЦТ и Sony](docs/research/crt/receivers.md) · [Луч, маска и разрешение](docs/research/crt/beam.md) · [Послесвечение и съёмка экрана](docs/research/crt/light.md) |
| Киноплёнка | [Эмульсия и зерно](docs/research/film/emulsion.md) · [Кинопроекторы](docs/research/film/transport.md) · [Телекино, PAL и VHS](docs/research/film/telecine.md) · [Дефекты плёнки и показа](docs/research/film/defects.md) |

В [карте исследований](docs/research/README.md) собраны открытые вопросы и следующие опыты. В [библиотеке](docs/sources/README.md) указаны стандарты, схемы и технические руководства с номерами страниц.
