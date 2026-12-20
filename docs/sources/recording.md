# Магнитная запись и архивное видео

[Библиотека](README.md) · [PAL VHS от ленты до телевизора](../research/magnetic/vhs-playback.md) · [Атлас видеоартефактов](../artifacts/video/atlas.md) · [Концепция движка](../engine.md)

## Формат и конкретные аппараты

| Документ и публикация | Что сверять |
| --- | --- |
| IEC **60756:1991**, изд. 2, [Non-broadcast video tape recorders – Time base stability](https://webstore.iec.ch/en/publication/3405) · [Предпросмотр SIST EN 60756:1999](https://cdn.standards.iteh.ai/samples/4025/b63961d9a7f0457c8513bbc38461419c/SIST-EN-60756-1999.pdf#page=8), идентичен EN 60756:1993 | С. 8–9 PDF, §§ 1–2.5 и [3.1–3.3](https://cdn.standards.iteh.ai/samples/4025/b63961d9a7f0457c8513bbc38461419c/SIST-EN-60756-1999.pdf#page=9), [скачок фазы и чередование полей](../research/magnetic/time-base.md), частота строк и нормирование смещения. Копия обрывается внутри § 4.1 |
| IEC **60774-1:1994**, *Helical-scan video tape cassette system using 12,65 mm magnetic tape on type VHS. Part 1. VHS and compact VHS video cassette system*. [Карточка IEC](https://webstore.iec.ch/en/publication/3425) · [Предпросмотр SIST EN 60774-1:1999](https://cdn.standards.iteh.ai/samples/4733/14deed314a24483e839e57eb8e9b47b7/SIST-EN-60774-1-1999.pdf#page=15) | На с. 15 PDF есть § 4.1 о размерах ленты. Для § 5.4–5.5 видны только пункты оглавления. Геометрию дорожек по этому фрагменту не проверить |
| JVC, *Video Technical Guide*, **VTG82063**. [Оглавление транскрипции Decode-ORC](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/) · [Section 1. VHS Basics Technology](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-1/) | [§ 1.1.3, табл. 1-1-1](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-1/#113-magnetic-tape-pattern) о скоростях и шаге, [§ 1.1.4](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-1/#114-vhs-luminance-signal-recording-system) о частотах ЧМ. § 1.1.8–1.1.9, рис. 1-1-18–25. Перенос частоты, поворот фазы второй дорожки и подавление наводок. Ссылка ведёт к оцифрованному тексту и рисункам |
| JVC, *Video Technical Guide*, VTG82063, [Section 3. Video Circuit](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-3/#322-recording-system). Транскрипция Decode-ORC со сканами рисунков | Рис. 3-2-2(B), 3-2-3 о полосе и предыскажениях. [Рис. 3-3-2–5](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-3/#336-automatic-noise-reduction-anr-circuit), LPA и сдвиг в LP. [Рис. 3-4-10–13](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-3/#343-principle-of-ynr-circuit), пары схем YNR. [Расчёт резкости и длины волны на ленте](../research/magnetic/vhs-detail.md) |
| JVC **HR-XV3EK**, *Service Manual*. [Архивная копия ManualsLib](https://www.manualslib.com/manual/1234408/Jvc-Hr-Xv3ek.html?page=20) | С. 20, § 4.3.1.1, рис. 4-3a. Контрольные точки, тестовая лента и момент переключения головок |
| Ampex **TBC-6**, *Digital Time-Base Corrector (PAL). Service Manual*, 1809670-01, август 1985. [Архивный PDF](https://vintage-cd.ru/sm/ampex_tbc-6_digital_time_base_corrector_pal.pdf) | [§ 2-2, с. 2-1](https://vintage-cd.ru/sm/ampex_tbc-6_digital_time_base_corrector_pal.pdf#page=23) и [§ 2-33–34, с. 2-25](https://vintage-cd.ru/sm/ampex_tbc-6_digital_time_base_corrector_pal.pdf#page=60). Принцип коррекции времени, маркер выпадения и замещение строк. Для разбора доступны проиндексированные выдержки, полный файл локально получить не удалось |
| H. Reelen, *S-VHS/CVBS to RGB Converter*. Elektor Electronics, сентябрь и октябрь 1990. [Перепечатка в CQ-TV № 156, ноябрь 1991, с. 9](https://batc.org.uk/wp-content/uploads/cq-tv156-1.pdf#page=11) | [Сравнение VHS и S-VHS](https://batc.org.uk/wp-content/uploads/cq-tv156-1.pdf#page=14). Издатель перепечатки, British Amateur Television Club, разместил скан всего выпуска. Первое издание указано в предисловии к статье |

## Архивная практика

[IASA-TC 06, Guidelines for the Preservation of Video Recordings](https://iasa-web.org/Guidelines-for-the-Preservation-of-Video-Recordings) · [Раздел D, PDF редакции 2018 года](https://www.iasa-web.org/sites/default/files/publications/IASA-TC_06-D_20180611.pdf#page=22). В § D.1.3.1.4.2 разбираются совместная работа магнитофона с корректором времени и ограничения аппаратов, восстанавливающих только синхронизацию. Для ссылки на конкретный абзац важна редакция.

### AV Artifact Atlas

В таблице собраны оригинальные карточки атласа. Они помогают сопоставить внешний вид дефекта с условиями воспроизведения. Наши [диагностические проверки](../artifacts/video/atlas.md) описаны отдельно.

| Карточка | Что искать при просмотре |
| --- | --- |
| [Head Switching Noise](https://www.avartifactatlas.com/artifacts/head_switching_noise.html) | Граница коммутации внизу полного растра и влияние обрезки |
| [Tracking Error](https://www.avartifactatlas.com/artifacts/tracking_error.html) | Изменение полосы помех при уходе головки с дорожки |
| [Skew Error](https://www.avartifactatlas.com/artifacts/skew_error.html) | Загиб вертикалей при несовпадении геометрии следа и пути чтения |
| [Video Dropout](https://www.avartifactatlas.com/artifacts/video_dropout.html) | Видимые последствия краткого провала сигнала головки |
| [TBC Processing Artifact](https://www.avartifactatlas.com/artifacts/tbc_processing_artifact.html) | Ошибки, возникающие на этапе коррекции времени |

## Аудиолента и гистерезис

[Паспорта лент, схемы кассетных дек, измерения и звук VHS](tape.md) · [Диагностика звуковых дефектов](../artifacts/audio/atlas.md)

- Jatin Chowdhury, [Real-Time Physical Modelling for Analog Tape Machines](https://dafx.de/paper-archive/details/Z5Ow_E5YHVxvndTAyeEuzA), DAFx-19, Бирмингем, 2019. [Статья в архиве конференции, PDF](https://www.dafx.de/paper-archive/2019/DAFx2019_paper_3.pdf). Физическая модель записи и пример магнитофона Sony TC-260.
- Jatin Chowdhury, [Digitizing Hysteresis](https://github.com/jatinchowdhury18/AnalogTapeModel/blob/master/Notes/Digitizing%20Hysteresis.md). Рабочие заметки автора о численном расчёте гистерезиса в AnalogTapeModel. В [концепции](../engine.md) использованы именно заметки. Статья выше даёт общий контекст.
