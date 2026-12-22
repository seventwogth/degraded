# Цветное телевидение, совместимость и передача

[Библиотека](README.md) · [Сравнение систем](../research/television/comparison.md) · [Атлас](../artifacts/video/atlas.md)

Для сравнения стандартов нужны три вида свидетельств. Таблица частот задаёт номиналы. Паспорт декодера показывает, какие варианты различает конкретная микросхема. Инструкция аппарата уточняет, какие из этих возможностей доступны на каждом входе и выходе.

## NTSC и SECAM

[Частоты и уровни NTSC-M](../research/television/ntsc.md) · [ЧМ и память SECAM](../research/television/secam.md)

| Документ и публикация | Что сверять |
| --- | --- |
| NTSC, [*NTSC Signal Specifications*](https://earlytelevision.org/pdf/ntsc_signal_specifications.pdf), декабрь 1953. Архив Early Television Foundation | С. 5–7, § D. Коэффициенты Y′, оси I′ и Q′, полоса и начало отсчёта фазы |
| [*RCA Review*, июнь 1953](https://www.worldradiohistory.com/ARCHIVE-RCA/RCA-Review/RCA-Review-1953-June.pdf#page=66). Скан World Radio History | С. 194, приложение B. Сопоставление предложений 1949–1950 и 1953 годов. Доступен индексированный фрагмент |
| FCC, [47 CFR § 73.682, *TV transmission standards*](https://www.govinfo.gov/content/pkg/CFR-2000-title47-vol4/pdf/CFR-2000-title47-vol4-sec73-682.pdf). GovInfo, издание от 01.10.2000 | (a)(5)–(6) о частотных отношениях. [Пункт (a)(22)](https://www.govinfo.gov/content/pkg/CFR-2000-title47-vol4/pdf/CFR-2000-title47-vol4-sec73-682.pdf#page=3) о строке 21. Историческая редакция |
| Tektronix, [*NTSC Video Measurements*](https://download.tek.com/document/25W_7247_1_rfs.pdf), 25W-7247-1, 2003 | Гл. 1–2. Нагрузка прибора, опорные уровни, синхроимпульсы и пакет цветовой синхронизации |
| **ГОСТ 7845-92**, «Система вещательного телевидения. Основные параметры. Методы измерений». [Текст MegaNorm](https://meganorm.ru/mega_doc/norm/gost_gosudarstvennyj-standart/22/gost_7845-92_gosudarstvennyy_standart_soyuza_ssr_sistema.html) · [Скан ГОСТРФ](https://www.gostrf.com/normadata/1/4294822/4294822290.pdf) | П. 1.2.3 и 1.2.9–1.2.19, приложения 3 и 4, табл. 7. Идентификация, девиация, коррекция, контрольные значения для цветных полос. Дата введения этой редакции — 01.01.1993 |
| С. В. Новаковский, [«Системе телевидения на 625 строк – полвека»](https://www.computer-museum.ru/connect/tv625_50.htm). Виртуальный компьютерный музей | Переход от 343 к 625 строкам, параметры 1944 года и переоборудование телецентра |
| Пётр Чачин, [«55 лет регулярному ТВ-вещанию по системе SECAM»](https://www.computer-museum.ru/articles/televidenie-i-radioveshchanie/5384/). IT News, 26.09.2022, перепечатка в Виртуальном компьютерном музее | Исторический обзор выбора системы и начала регулярных передач в СССР |
| Deutsches Museum, [архив Вальтера Бруха, NL 101](https://www.deutsches-museum.de/forschung/archiv/nachlaesse/nachlass/b/bruch-walter) | Биографическая справка и опись фонда по истории PAL |

Международные таблицы ITU-R BT.470-6, BT.1700, BT.1701-1 и BT.601-7 собраны в [разделе о стандартах](television.md). Для сравнения способов восстановления цветности см. также [EBU Technical Review, № 256, § 2.5 и 3](https://tech.ebu.ch/files/live/sites/tech/files/shared/techreview/trev_256-tutorial.pdf#page=8).

## Что различают устройства

| Документ и публикация | Что сверять |
| --- | --- |
| Analog Devices, [AD725, RGB to NTSC/PAL Encoder](https://www.analog.com/media/en/technical-documentation/data-sheets/AD725.pdf) | С. 1–2, 8 и 14–16. Нагрузки, матрица, согласование задержек и режектор YTRAP |
| Philips, [TDA8395, SECAM decoder](https://filur.net/userdata/modules/productFiles/file_nrFIAbb.pdf). Предварительная спецификация, октябрь 1991, архивная копия | С. 2, 4, 6. Внешняя задержка, калибровка, идентификация и гистерезис |
| Texas Instruments, [TVP5147M1](https://www.ti.com/lit/ds/symlink/tvp5147m1.pdf#page=25), SLES140G, февраль 2012 | Табл. 2-2. PAL-M, PAL-N и Nc, PAL-60, NTSC-4.43. Сопоставить с [ADV7181, с. 21](https://www.analog.com/media/en/technical-documentation/data-sheets/ADV7181.pdf#page=21) и [разбором приёмников](receivers.md) |
| Analog Devices EngineerZone, [ответ о распознавании NTSC-J микросхемой ADV7281A-M](https://ez.analog.com/video/f/q-a/548605/adv7281a-m-video-format-detection-feature) | Комментарий техподдержки об автоматическом определении pedestal. Относится к серии ADV728x |
| C. K. P. Clarke, N. E. Tanton, [*Digital standards conversion. Interpolation theory and aperture synthesis*](https://downloads.bbc.co.uk/rd/pubs/reports/1984-20.pdf#page=7). BBC RD 1984/20, декабрь 1984 | § 1.1, 5 и 6. Сравнение обработки по двум, трём и четырём полям. [Рис. 72](https://downloads.bbc.co.uk/rd/pubs/reports/1984-20.pdf#page=52) показывает действие фильтра цветности |

## Варианты записи VHS

[Сравнение четырёх способов записи цвета](../research/magnetic/colour-recording.md) · [Магнитная запись и дефекты](recording.md)

| Документ и публикация | Что сверять |
| --- | --- |
| JVC, *Video Technical Guide*, VTG82063. [Раздел 1](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-1/) · [Раздел 3](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-3/). Транскрипция Decode-ORC | § 1.1.6–1.1.11 и 3.1.2–3.1.6. Сверять формулы со сканами спектров [NTSC](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/assets/JVC-Video-Technical-Guide-VTG82063-part1-page-99-img-180.jpeg), [PAL](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/assets/JVC-Video-Technical-Guide-VTG82063-part1-page-99-img-181.jpeg), [SECAM](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/assets/JVC-Video-Technical-Guide-VTG82063-part1-page-100-img-182.jpeg) и [MESECAM](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/assets/JVC-Video-Technical-Guide-VTG82063-part1-page-100-img-183.jpeg). В тексте есть расхождение по частоте NTSC |
| Grundig, [сервисное руководство GV26-6000-6300](https://electronicsandbooks.com/edt/manual/Hardware/G/Grundig/Video/527_40%20199609%20GV26-6000-6300%20%5B78%5D.pdf#page=29), архив Electronics and Books | С. 29 PDF, преобразователь цветности 5,06 МГц. Доступен индексированный фрагмент. Точные значения для расчётного примера получены из схемы JVC |
| JVC HR-J277MS / HR-J271MS, инструкция пользователя. [С. 32](https://www.manualslib.com/manual/84112/Jvc-Hr-J271ms.html?page=32) · [С. 33](https://www.manualslib.com/manual/84112/Jvc-Hr-J271ms.html?page=33). Архив ManualsLib | Варианты записи и воспроизведения, примечания о SECAM, MESECAM и выводе на телевизор PAL |

## Передача, служебные строки и механическая развёртка

[От антенны до экрана](../research/television/transport.md)

| Документ и публикация | Что сверять |
| --- | --- |
| Analog Devices, [*Video Basics*](https://www.analog.com/en/resources/technical-articles/2022/07/16/07/16/basics-of-analog-video.html) | Обзор композитной и компонентной передачи. Состав линий и место разделения Y/C |
| Maxim, [MAX9597](https://www.analog.com/media/en/technical-documentation/data-sheets/max9597.pdf#page=12) и [MAX442](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX442.pdf#page=7). Архив производителя Analog Devices | С. 12 первого паспорта о коммутации SCART. С. 7 второго о работе на кабель 75 Ом |
| ITU-R [BT.1124-3](https://www.itu.int/dms_pubrec/itu-r/rec/bt/R-REC-BT.1124-3-200106-I%21%21PDF-E.pdf#page=11), июнь 2001 | § 1.3. Размещение опорного сигнала GCR, вариант C, и выбор момента обновления коррекции для PALplus |
| Texas Instruments, [*TVP5150A VBI Quick Start*](https://www.ti.com/lit/an/sleu046/sleu046.pdf), SLEU046, октябрь 2003 | Табл. 1 и примеры настройки. Номера строк и объём данных Closed Captions |
| ETSI, [EN 300 706 V1.2.1, *Enhanced Teletext specification*](https://www.etsi.org/deliver/etsi_en/300700_300299/300706/01.02.01_60/en_300706v010201p.pdf#page=15), апрель 2003 | § 5–7 о пакете и адресации. [§ 12.1–12.2](https://www.etsi.org/deliver/etsi_en/300700_300299/300706/01.02.01_60/en_300706v010201p.pdf#page=67) об управляющих кодах, позициях и удержании мозаики |
| Baird, [*Televisor*, Disc Model](https://www.earlytelevision.org/pdf/baird_televisor_brochure.pdf#page=6). Скан инструкции, Early Television Foundation | § 1–2. Устройство диска, форма отверстий, скорость, неоновая лампа |
| Dupouy и Neige, [*Replica of the John L. Baird Televisor*](https://www.earlytelevision.org/dupouy/la-radiovision.fr/a-plessey.html). Архив Early Television Foundation | Реконструкция аппарата, направление прохода и способ стабилизации. Отделять особенности реплики от оригинальной инструкции |
| Science Museum Group, [Experimental television receiver used by JL Baird in demonstration](https://collection.sciencemuseumgroup.org.uk/objects/co34789) | 30 отверстий на диске и модуляция неоновой лампы в приёмнике. [Принцип модели DISC-01](../research/television/nipkow.md) |
| Edward S. Curtis, [Miss Hopi](https://www.loc.gov/pictures/collection/ecur/item/2025162164/), Library of Congress, LC-DIG-ds-18076, 1905 | [Исходная фотография](../../experiments/nipkow/portrait.jpg) для [демонстрации механического телевидения](../../experiments/nipkow/README.md) |
