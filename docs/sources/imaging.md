# Изображение и передача данных

[Библиотека](README.md) · [Концепция движка, главы 5–10](../engine.md#film)

## Светочувствительные материалы и дисплеи

| Публикация | Что искать |
| --- | --- |
| Kodak, [VISION3 500T Color Negative Film 5219/7219](https://www.kodak.com/en/motion/product/camera-films/500t-5219-7219/) · [Технический лист Kodak, PDF](https://www.kodak.com/content/products-brochures/motion-picture/KODAK-VISION3-5219-7219-technical-information.pdf) | Характеристические кривые конкретной эмульсии и условия экспонирования. См. [эмульсия и зерно](../research/film/emulsion.md) и [библиография по киноплёнке](film.md) |
| E Ink, [Electronic Ink. How It Works](https://www.eink.com/tech/detail/How_it_works) | Объяснение электрофоретического принципа от производителя. Для временных характеристик конкретной матрицы ещё нужен её паспорт. См. [дисплеи](../engine.md#display) |

## Дизеринг и символьная графика

Для [сравнения методов](../engine.md#ascii) полезно читать авторскую публикацию вместе с иллюстрациями и примерами.

- Alan Wolfe, Nathan Morrical, Tomas Akenine-Möller, Ravi Ramamoorthi, [Spatiotemporal Blue Noise Masks](https://research.nvidia.com/publication/2022-07_spatiotemporal-blue-noise-masks), Eurographics Symposium on Rendering, 2022. На странице NVIDIA Research есть полный текст и материалы исследования.
- NVIDIA Technical Blog, [Rendering in Real Time with Spatiotemporal Blue Noise Textures, Part 1](https://developer.nvidia.com/blog/rendering-in-real-time-with-spatiotemporal-blue-noise-textures-part-1/). Практический разбор масок, пространственного спектра и поведения во времени. Именно этот разбор указан в концепции.
- Xuemiao Xu, Linling Zhang, Tien-Tsin Wong, [Structure-based ASCII Art](https://doi.org/10.1145/1778765.1778789), ACM Transactions on Graphics, т. 29, № 4, статья 52, 2010. [Страница авторов](https://ttwong12.github.io/papers/asciiart/asciiart.html) · [Авторская копия PDF](https://ttwong12.github.io/papers/asciiart/asciiart.pdf). Сравнение формы глифов и контуров с учётом небольших несовпадений положения.

## Кодирование и звуковая передача

| Публикация | Что искать |
| --- | --- |
| ITU-T [T.81, редакция 09/1992](https://www.itu.int/rec/T-REC-T.81-199209-I/en) · [Поправки и другие записи ITU](https://www.itu.int/rec/T-REC-T.81/en) | JPEG, структура сжатых данных и последовательное кодирование с дискретным косинусным преобразованием. См. [цифровая деградация](../engine.md#digital) |
| ITU-T [H.262, MPEG-2 Video](https://www.itu.int/rec/T-REC-H.262/en) | Официальный перечень редакций и поправок. Структура изображений, компенсация движения и зависимости кадров. В [концепции](../engine.md#digital) конкретная редакция пока не выбрана |
| Martin Bruchanov, [Image Communication on Short Waves](https://www.sstv-handbook.com/), [глава 4, Formats of Slow-Scan TV Transmission, PDF](https://www.sstv-handbook.com/download/sstv_04.pdf) | § 4.2.3, рис. 4.5. Порядок цветовых проходов и развёртка строки Martin M1. Редакция 13.11.2025, табл. 4.4. [Полная книга, § 3.6.1, § 7.3, рис. 7.9](https://www.sstv-handbook.com/download/sstv-handbook.pdf) о ходе по собственным часам. См. [изображение через звук](../engine.md#cross) и [SSTV-01](../research/cross/sstv.md) |
| JL Barber (N7CXI), [Proposal for SSTV Mode Specifications](https://www.classicsstv.com/downloads/daytonpaper.pdf), Dayton SSTV Forum, 20 мая 2000 | С. 1, 2 и 4 PDF. Происхождение значений, округление, биты VIS, порядок интервалов Martin 1. См. [SSTV-01](../research/cross/sstv.md) |
| [QSSTV, Receive SSTV Window](https://qsl.net/on4qz/qsstv/manual/_r_x_s_s_t_v.html) и [MMSSTV Help, копия Clackamas ARES](https://clackamasares.org/wp/wp-content/uploads/2018/05/MMSSTV-help.pdf#page=33) | Пункт Auto-slant и с. 33 PDF о калибровке частоты звуковой карты. См. [часы приёмника](../research/cross/sstv.md#2-что-можно-узнать-из-звука) |
| GNU Radio, [quadrature_demod_cf, C++ API 3.9.4.0](https://www.gnuradio.org/doc/doxygen-v3.9.4.0/classgr_1_1analog_1_1quadrature__demod__cf.html) | Формула угла произведения соседних комплексных отсчётов. См. [приёмник в опыте](../research/cross/sstv.md#приёмник-в-опыте) |
| András Veres-Szentkirályi, [pySSTV 0.5.10](https://pypi.org/project/pySSTV/0.5.10/), colaclanth, [sstv, версия 3e556ee](https://github.com/colaclanth/sstv/tree/3e556eee8ad4c4425799cb652bac26ee58f8e113) | Внешние реализации передатчика и приёмника. Классы MartinM1 и SSTVDecoder. [Порядок обмена WAV](../../experiments/scan/README.md#обмен-с-другими-программами) |

## Обработка и переход между средами

| Публикация | Что искать |
| --- | --- |
| BOSS, [DD-3T Digital Delay, Owner’s Manual](https://static.roland.com/assets/media/pdf/DD-3T_eng01_W.pdf) | Таблица MODE, диапазоны задержки. См. [звук через педаль](../research/cross/README.md#effects) |
| James P. Crutchfield, [Spatio-Temporal Complexity in Nonlinear Image Processing](https://csc.ucdavis.edu/~cmg/papers/Crutchfield.IEEETransCircSys1988.pdf), IEEE Transactions on Circuits and Systems, 1988 | § II, с. 770–771. Оптические и электронные преобразования в [петле видеообратной связи](../research/cross/README.md#feedback) |
| Martin Maltz, Raja Balasubramanian, [Multigeneration Color Copying](https://library.imaging.org/admin/apis/public/api/ist/website/downloadArticle/cic/2/1/art00015), IS&T / SID, 1994 | С. 54–55. Изменение штрихов, полутонов и цветового шума при [многократном копировании](../research/cross/README.md#generations) |
| Daniel W. Griffin, Jae S. Lim, [Signal Estimation from Modified Short-Time Fourier Transform](https://dub.ucsd.edu/CATbox/Reader/GriffinLimMSTFT.pdf), IEEE TASSP 32(2), 1984 | С. 236–238. Оценка сигнала по изменённому спектру и заданному модулю. См. [синтез спектрограммы](../research/cross/README.md#other) |
| Tektronix, [TDS 410A, TDS 420A & TDS 460A User Manual](https://download.tek.com/manual/070921900.pdf#page=102), 070-9219-00 | Display Modes, табл. 3–2. Назначение каналов для [показа XY](../research/cross/README.md#other) |
| John P. Livadary, [Effects of Optical Slits in Variable Area Sound Recording](https://www.worldradiohistory.com/Archive-Electronics/30s/Electronics-1931-04.pdf#page=17), Electronics, апрель 1931, скан World Radio History | С. 17 PDF. Механизм модуляции и конечная ширина щели записи [оптической фонограммы](../research/cross/README.md#other) |
