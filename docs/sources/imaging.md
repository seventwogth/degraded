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
| James P. Crutchfield, [Spatio-Temporal Complexity in Nonlinear Image Processing](https://csc.ucdavis.edu/~cmg/papers/Crutchfield.IEEETransCircSys1988.pdf), IEEE Transactions on Circuits and Systems, 1988 | § II, с. 770–771. Оптические и электронные преобразования в [петле видеообратной связи](../research/cross/README.md#feedback) |
| Rochester Institute of Technology, [How the Photocopier Evolved into the Laser Printer](https://www.rit.edu/ipi/dp3/newsletter-archive/v11/photocopier-evolved-laser-printer) | Экспозиция от отражённого света, разряд фотопроводника, проявление и перенос в [модели копира](../research/cross/copier.md) |
| Brother, [White spots or black spots at 94 mm intervals](https://support.brother.com/g/b/faqend.aspx?c=us&faqid=faq00000701_009&lang=en&prod=mfcl2707dw_us) | Пример связи шага пятен с барабаном. В [PRINT-01](../research/cross/copier.md) шаг выбран для короткого листа |
| Martin Maltz, Raja Balasubramanian, [Multigeneration Color Copying](https://library.imaging.org/admin/apis/public/api/ist/website/downloadArticle/cic/2/1/art00015), IS&T / SID, 1994 | С. 54–55. Изменение штрихов, полутонов и цветового шума при [многократном копировании](../research/cross/README.md#generations) |
| Daniel W. Griffin, Jae S. Lim, [Signal Estimation from Modified Short-Time Fourier Transform](https://dub.ucsd.edu/CATbox/Reader/GriffinLimMSTFT.pdf), IEEE TASSP 32(2), 1984 | С. 236–238. Оценка сигнала по изменённому спектру и заданному модулю. См. [синтез спектрограммы](../research/cross/README.md#other) |
| Tektronix, [2215 Oscilloscope Service Manual](https://download.tek.com/manual/tek_2215_service.pdf#page=30) | X-Y Operation. Каналы отклонения и сравнение фаз по фигурам Лиссажу в [XY-01](../research/cross/xy.md) |
| Tektronix, [2205 Analog Oscilloscope](https://www.tek.com/en/datasheet/2205-analog-oscilloscope) | Фокусировка, яркость и вход модуляции Z. В [модели](../research/cross/xy.md) ток задан в относительных единицах |
| Tektronix, [TDS 410A, TDS 420A & TDS 460A User Manual](https://download.tek.com/manual/070921900.pdf#page=102), 070-9219-00 | Display Modes, табл. 3–2. Назначение каналов для [показа XY](../research/cross/README.md#other) |
| John P. Livadary, [Effects of Optical Slits in Variable Area Sound Recording](https://www.worldradiohistory.com/Archive-Electronics/30s/Electronics-1931-04.pdf#page=17), Electronics, апрель 1931, скан World Radio History | С. 17 PDF. Механизм модуляции и конечная ширина щели записи [оптической фонограммы](../research/cross/README.md#other) |

<a id="pedals"></a>
## Гитарные педали и измерение звукового тракта

| Публикация | Где использована |
| --- | --- |
| BOSS, [DD-3T Digital Delay, Owner’s Manual](https://static.roland.com/assets/media/pdf/DD-3T_eng01_W.pdf), 2019 · [DD-3T, Specifications](https://www.boss.info/global/products/dd-3t/) · [DS-1, Specifications](https://www.boss.info/global/products/ds-1/) | Panel Descriptions, MODE, DIRECT OUT, FEEDBACK, E.LEVEL. Номинальные напряжения, сопротивления и раздельные ветви в [FX-01, § 1](../research/cross/pedals.md#1-что-известно-о-приборах) |
| Roland, [DD-3, Owner’s Manual](https://static.roland.com/assets/media/pdf/DD-3_eng01_W.pdf) · [DD-3(T), Service Notes, третья редакция, май 2002](https://stompboxelectronics.com/wp-content/uploads/2024/06/BOSS-DD-3T-Service-Notes.pdf), копия Stompbox Electronics | С. 1–2, 8, 10 сервисного руководства. Ревизии DD-3, разница полос, подстройка генератора, схема. [Сопоставление с DD-3T](../research/cross/pedals.md#1-что-известно-о-приборах) |
| Francisco Bernardo, Matthew Davison, Andrew McPherson, [Impedance Synthesis for Hybrid Analog-Digital Audio Effects](https://www.dafx.de/paper-archive/2025/DAFx25_paper_55.pdf), DAFx25 · [измерения, версия 36c9cf5](https://github.com/frantic0/dafx25/tree/36c9cf56381c86d862fab640ee6b6005cb965863) | § 4–5, рис. 2–5, уравнение (3). Схема DS-1, макет отдельной пары, параметры 1N4148. [Повтор обработки 12 осциллограмм](../../experiments/scan/pedals.md#сопоставить-модель-с-данными-dafx25) |
| David T. Yeh, Jonathan Abel, Julius O. Smith, [Simulation of the Diode Limiter in Guitar Distortion Circuits by Numerical Solution of Ordinary Differential Equations](https://dafx.labri.fr/main/papers/p197.pdf), DAFx-07 | § 1.3, 2.1.3, 2.3. Уравнение узла и устойчивость интегрирования в [модели ограничителя](../research/cross/pedals.md#3-ограничитель-с-памятью) |
| Julen Kahles, Fabian Esqueda, Vesa Välimäki, [Oversampling for Nonlinear Waveshaping, Choosing the Right Filters](https://acris.aalto.fi/ws/portalfiles/portal/34665796/ELEC_Kahles2019_Oversampling_JAES.pdf), JAES 67(6), 2019, с. 440–449 | Рис. 2 и § 2.3. Интерполяция, фильтрация перед прореживанием. [Сравнение расчёта от 48 до 768 кГц](../research/cross/pedals.md#3-ограничитель-с-памятью) |
| Felix Eichas, Marco Fink, Udo Zölzer, [Feature Design for the Classification of Audio Effect Units by Input/Output Measurements](https://www.ntnu.edu/documents/1001201110/1266017954/DAFx-15_submission_6.pdf), DAFx-15 | § 2.1.3 и 5. Задержка с повторениями и ограничения тестовых сигналов. [Протокол измерений](../research/cross/pedals.md#7-какие-измерения-нужны-для-профиля-устройства) |
| Antonin Novak, Pierrick Lotton, Laurent Simon, [Synchronized Swept-Sine, Theory, Application, and Implementation](https://aes.org/publications/elibrary/elibrary-page/?id=18042), JAES 63(10), 2015, с. 786–798 · [Разбор автора](https://www.ant-novak.com/pages/sss/) | Генерация свипа, временные сдвиги гармоник и фаза. [Измерение нелинейного тракта](../research/cross/pedals.md#7-какие-измерения-нужны-для-профиля-устройства) |
| Colin Raffel, Julius O. Smith, [Practical Modeling of Bucket-Brigade Device Circuits](https://www.dafx.de/paper-archive/2010/DAFx10/RaffelSmith_DAFx10_P42.pdf), DAFx-10 | § 2.1 и рис. 5–6. Частота переноса заряда, входной и выходной фильтры. [Границы применимости модели эха](../research/cross/pedals.md#7-какие-измерения-нужны-для-профиля-устройства) |
