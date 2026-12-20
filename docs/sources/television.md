# Телевидение и стандарты

[Библиотека](README.md) · [Паспорт PAL 625/50](../research/television/pal-reference.md) · [Опыт PAL-01](../research/television/pal.md)

## От композитного сигнала к эфиру

| Документ и публикация | Что сверять |
| --- | --- |
| ITU-R **BT.470-6** (11/1998), *Conventional television systems*. [Карточка исторической редакции](https://www.itu.int/rec/R-REC-BT.470-6-199811-S/en) · [PDF ITU](https://www.itu.int/dms_pubrec/itu-r/rec/bt/R-REC-BT.470-6-199811-S!!PDF-E.pdf) | Таблицы 1-1, 1-2 и 2, рисунки 1–5. Номиналы строк и полей, оси цветности, последовательность гашения burst. Основа первого опыта |
| ITU-R **BT.1700-0** (02/2005), *Characteristics of composite video signals for conventional analogue television systems*. [Карточка и архив ITU](https://www.itu.int/rec/R-REC-BT.1700-0-200502-I/en) · [Список редакций](https://www.itu.int/rec/R-REC-BT.1700/en) · [Транскрипция Decode-ORC](https://decode-orc.github.io/analogue-video-specifications/video_formats/BT-1700-E/BT-1700-E/) | Приложение 1, часть B, таблицы 1–3 и [рис. 8](https://decode-orc.github.io/analogue-video-specifications/video_formats/BT-1700-E/BT-1700-E/#burst-blanking-sequences). Восьмиполевой цикл. В HTML есть ошибки индексов, полную сверку с оригинальным архивом предстоит выполнить |
| ITU-R **BT.1701-1** (08/2005), *Characteristics of radiated signals of conventional analogue television systems*. [Карточка](https://www.itu.int/rec/R-REC-BT.1701-1-200508-I/en) · [PDF ITU](https://www.itu.int/dms_pubrec/itu-r/rec/bt/R-REC-BT.1701-1-200508-I%21%21PDF-E.pdf#page=2) | Приложение 1, таблица 1, строки 1–10. Системы B и G, ширина радиоканала, положение несущих, полярность модуляции |

## Растр, служебные данные и декодирование

| Документ и публикация | Что сверять |
| --- | --- |
| ITU-R **BT.601-7** (03/2011), *Studio encoding parameters of digital television for standard 4:3 and wide-screen 16:9 aspect ratios*. [PDF ITU](https://www.itu.int/dms_pubrec/itu-r/rec/bt/R-REC-BT.601-7-201103-I%21%21PDF-E.pdf#page=4) | § 2.5.1 и [таблица 4:2:2](https://www.itu.int/dms_pubrec/itu-r/rec/bt/R-REC-BT.601-7-201103-I%21%21PDF-E.pdf#page=9). Матрица Y′, частоты дискретизации и цифровые уровни |
| EBU **R92-1999**, *Active picture area and picture centring in analogue and digital 625/50 television systems*. [Карточка EBU](https://tech.ebu.ch/publications/r092) · [PDF EBU](https://tech.ebu.ch/docs/r/r092.pdf) | С. 1. Центральные 702 отсчёта из 720 и положение центра изображения |
| ETSI **EN 300 294 V1.3.2** (04/1998), *625-line television Wide Screen Signalling (WSS)*. [PDF ETSI](https://www.etsi.org/deliver/etsi_en/300200_300299/300294/01.03.02_60/en_300294v010302p.pdf#page=6) | § 4.1–4.2. Содержимое строки 23, тактовая частота, бифазный код, группы битов и область контроля чётности |
| ETSI **ETS 300 731** (03/1997), *Enhanced 625-line Phased Alternate Line (PAL) television. PALplus*. [PDF ETSI](https://www.etsi.org/deliver/etsi_i_ets/300700_300799/300731/01_60/ets_300731e01p.pdf#page=12) | С. 12–18 и § 6.5–6.6. Вертикальное преобразование, сигнал в чёрных полосах и опорные участки строк 23 и 623 |
| EBU Sub-group G4, *Principles of operation of video encoders and decoders in the production domain*. EBU Technical Review, № 256, лето 1993, с. 57–70. [Страница статьи](https://tech.ebu.ch/publications/trev_256-tutorial) · [PDF EBU](https://tech.ebu.ch/files/live/sites/tech/files/shared/techreview/trev_256-tutorial.pdf#page=4) | С. 59–66. Методы разделения Y/C, простой PAL и PAL с задержкой. См. [приёмники](../research/devices/sync-and-colour.md) и [атлас](../artifacts/video/atlas.md) |
