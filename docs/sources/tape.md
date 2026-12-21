# Магнитный слой, кассетные деки и звук VHS

[Библиотека](README.md) · [Магнитная видеозапись](recording.md) · [Карта исследований](../research/README.md) · [Атлас звука](../artifacts/audio/atlas.md)

## Поле, запись и воспроизведение

| Публикация | Что сверять |
| --- | --- |
| E. Stanley Busby, *Principles of Magnetic Recording*, *Analog Tape Recording*. [Главы в библиотеке Society of Broadcast Engineers](https://sbe.org/handbook/fundamentals/Audio/Audio-Magnetic_Recording.pdf) | С. 6–10 PDF о петле, смещении и стирании. С. 13–15 о потерях, с. 18–27 о шуме, подмагничивании и коммутации. С. 34 о механике. Для (6.2.3) и (6.2.4) см. [проверку нормировки](../research/magnetic/heads.md) |
| BBC Research Department, *Digital magnetic recording: conventional saturation techniques*, 1972/9. [Скан BBC](https://downloads.bbc.co.uk/rd/pubs/reports/1972-09.pdf#page=8) | § 2.2–2.5, печатные с. 2–3. Импульс от перехода намагниченности, эффективный зазор и первый ноль. Здесь разбирается запись с насыщением. Общая часть с аудио — геометрия воспроизведения |
| *Handbook for Sound Engineers*, гл. 28, *Magnetic Recording and Playback*. [Архивная копия, с. 1051](https://belglas.com/wp-content/uploads/2018/03/handbook-for-sound-engineers.pdf#page=1080) | Доступен проиндексированный фрагмент § 28.2.4.2 Head Azimuth, табл. 28-2 и пример для дорожки 250 mil. Независимая проверка формулы по фазе |
| MathWorks, [Minimum four-term Blackman-Harris window](https://www.mathworks.com/help/signal/ref/blackmanharris.html) | Раздел Algorithms. Коэффициенты окна для [пересчёта между временем и расстоянием](../../experiments/tape/heads.md#как-движок-читает-ленту) |
| Recording The Masters, **SM911**, *Technical Data*, 2022. [PDF](https://static1.squarespace.com/static/62798251da32f57e31bea13d/t/62f214ac70d3466235ef7081/1660032174137/fiche_sm911_rtm_2022.pdf) · [Копия Audio Marketing](https://audiomarketing.net/RECTHEMASTERS/fiche_sm911_rtm_2022.pdf) | С. 2–5. Три скорости, ΔS10, MOL, SOL, шум, толщина покрытия, поле и методика. Обе загруженные копии совпадают побайтно. [Пересчёт потока и рабочая точка](../research/magnetic/recording.md) |
| TDK, **SA90**, [репродукция вкладыша 1988 года](https://tapeartrepros.sergiostuff.com/wp-content/uploads/2023/12/Packaging_TDK-SA-90_1988.pdf#page=2) | С. 2, 1⅞ дюйма/с, указанные для данных 0,6 мм, коррекция 70 мкс и опора 250 нВб/м. Реконструкция упаковки сторонним архивом. Не заменяет стандарт размеров и протокол измерения |
| J. Chowdhury, *Real-Time Physical Modelling for Analog Tape Machines*, DAFx-19, 2019. [PDF конференции](https://www.dafx.de/paper-archive/2019/DAFx2019_paper_3.pdf) · [Записи автора о дискретизации](https://github.com/jatinchowdhury18/AnalogTapeModel/blob/master/Notes/Digitizing%20Hysteresis.md) | С. 3–5, уравнение намагниченности, передискретизация и рис. 9 для TC-260. Использованы проиндексированные фрагменты. [Исходная запись в библиотеке](recording.md) |

## Аппараты и режимы

| Публикация | Что сверять |
| --- | --- |
| [«Маяк-232 стерео», «Маяк-233 стерео». Инструкция по ремонту](https://djvu.online/file/1hr2BO5dfJZLb), 1986. Архивный скан и OCR | С. 12–13, § 1.6.6 о ГСП 5.418.001, далее плата ПШ 2.067.030. В таблице неисправностей искать «Коэффициент детонации». В OCR путаются латинские и кириллические обозначения |
| [«Вега МП 122С». Инструкция по ремонту](https://djvu.online/file/tuYtkDta0uzPI), 1988. Архивный скан и OCR | С. 16–17 о [компандере](../research/magnetic/noise.md) и включении ГСП. Для обратной связи скорости искать «Блок ведущего двигателя» и «индукционный датчик» |
| Sony, *TC-K611S / K707ES / K711S Service Manual*. [Скан Retronik](http://retronik.silicium.org/DOCUMENTS/Audiovideo/Sony/Sony-TC-K611S-Service-Manual.pdf) · [Просмотр ManualsLib](https://www.manualslib.com/manual/3514671/Sony-Tc-K611s.html) | С. 1, разные методы измерения детонации и контрольные частоты Dolby. С. 12–13, электрические проверки по порядку. Для тока потребления и смещения рабочей точки используются разные тестовые кассеты |
| Nakamichi, *CR-4 / CR-3 Owner’s Manual*. [Скан в архиве Ричарда Хесса](https://www.richardhess.com/manuals/Nakamichi/CR4-CR3_OwnersManual.pdf) | С. 5, селекторы и контроль до/после ленты. С. 8, Independent Eq Switch и пример нестандартной пары типа ленты и коррекции |
| Nakamichi, *Dragon*, [буклет в архиве Ричарда Хесса](https://www.richardhess.com/manuals/Nakamichi/dragon_folder.pdf#page=4) | С. 4, рис. 1–5. Конструкция разделённой секции головки, фазовый детектор и привод NAAC. Рекламный материал, используем блок-схему |
| JVC, *Video Technical Guide VTG82063*, транскрипция Decode-ORC. [Гл. 1](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-1/) · [Гл. 4](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-4/) · [Гл. 7](https://decode-orc.github.io/analogue-video-specifications/vhs/JVC-Video-Technical-Guide-VTG82063/section-7/) | Табл. 1-1-1 о геометрии. Рис. 4-2-21…23 о поиске трекинга. § 7.1–7.3 о независимой озвучке, глубине записи и удержании сигнала. [Пересчёт величин из § 7.2.4](../research/magnetic/vhs-audio.md) |

## Динамика, механика и хранение

| Публикация | Что сверять |
| --- | --- |
| R. Dolby, *A 20 dB Audio Noise Reduction System for Consumer Applications*, JAES 31(3), март 1983. [Статья в приложении к руководству Dolby 422](https://www.richardhess.com/manuals/Dolby/dolby_422.pdf#page=44) | С. 44–58 PDF, сравнение B и C, рабочие уровни каскадов, рис. 6–7 о спектральной коррекции |
| S. Cossette, *A New Analog Recording Process for Consumer Recording Formats*, AES Convention 89, препринт 3004, сентябрь 1990. [В том же PDF](https://www.richardhess.com/manuals/Dolby/dolby_422.pdf#page=60) | С. 61, 64–68 PDF, фиксированные и скользящие полосы S, рис. 12, § 3.2. Две публикации в одном файле |
| dbx Professional Products, *Model 140X Type II Noise Reduction Unit, Owner’s Manual*. [Скан](https://steampoweredradio.com/pdf/dbx/manuals/DBX%20Model%20140X%20Type%20II%20Noise%20Reduction%20Unit%20Manual.pdf) | С. 3 и 13 PDF. RMS, характеристики управляющей цепи и различия Type I / II |
| Wang Hongwei, Virtins Technology, *Wow and Flutter Measurement using Multi-Instrument*, ред. 02, 18.09.2020. [PDF](https://virtins.com/doc/Wow-and-Flutter-Measurement-using-Multi-Instrument.pdf) | С. 3–5 и 21–22. Полосы, статистический пик, тесты 3, 6 и 7. [Контрольные расчёты](../research/magnetic/transport.md) относятся к этой методике |
| IASA-TC 04, [§ 5.4.10, Égalisation de lecture](https://www.iasa-web.org/book/export/html/3388) · [§ 5.4.11, Noise Reduction](https://www.iasa-web.org/tc04/magnetic-tapes-noise-reduction) | Проиндексированные таблица постоянных времени, включая ранние кассеты, и п. 5.4.11.2 о согласовании уровня и АЧХ. В первом случае доступна французская версия |
| J. W. C. Van Bogart, National Media Laboratory, *Magnetic Tape Storage and Handling: A Guide for Libraries and Archives*, июнь 1995. [Копия в CLIR](https://www.clir.org/wp-content/uploads/sites/6/2017/02/pub54.pdf) | С. 9–14 PDF о материалах, с. 23–24 о магнитных полях, словарь на с. 44–47. Использованы описания механизмов повреждения |
