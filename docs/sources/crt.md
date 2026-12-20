# Кинескопы, развёртка и измерение света

[Библиотека](README.md) · [Реальные аппараты](../research/crt/receivers.md) · [Оптика луча](../research/crt/beam.md) · [Излучение и съёмка](../research/crt/light.md) · [Атлас](../artifacts/video/atlas.md)

## Схемы, приборы и режимы

| Публикация | Где искать |
| --- | --- |
| Д. Р. Бухман, А. Г. Кротченков, П. С. Обласов, И. В. Петкевич, Е. М. Шпильман. [Унифицированный стационарный цветной телевизор 2УСЦТ](https://djvu.online/file/fbTf0JmOWP1vO). Радио и связь, 1988, МРБ 1126, ISBN 5-256-00085-3. Скан с распознанным текстом | С. 9, 18–20 о гашении и двух петлях АПЧиФ. Конец гл. 2 об ограничении тока лучей. Начало гл. 3 и § 3.4 о 61ЛК4Ц и 61ЛК5Ц. Для поиска дефекта в OCR использовать слова «светлые линии обратного хода». Начертания позиционных обозначений в OCR ненадёжны |
| Sony, *Service Manual, FE-2 Chassis*, KV-28LS35B/E/U, KV-32LS35B/E/U. 9-927-406-01, май 2001. [Копия на Electronica PT](https://www.electronica-pt.com/media/kunena/attachments/legacy/files/Sony_chassis_FE2.pdf) · [Постраничный просмотр](https://www.manualslib.com/manual/695084/Sony-Fd-Trinitron-Kv-28ls35b.html) | § 3-2 о сведении, § 4-1 о геометрии. [§ 5-1, блок-схемы](https://www.electronica-pt.com/media/kunena/attachments/legacy/files/Sony_chassis_FE2.pdf#page=23). В PDF есть развороты. Платы VM для двух размеров различаются, см. список деталей |
| Sony, *Trinitron Color Video Monitor, Service Manual*, PVM-20M2 / 20M4. [Архив скана](https://archive.org/details/SonyPVM20M220M4ServiceManual) · [PDF](https://archive.org/download/SonyPVM20M220M4ServiceManual/Sony%20PVM%2020M2_%20-%2020M4_%20Service%20Manual.pdf) | С. 2 включает также PVM-14M2U/E и 14M4U/E. С. 8 содержит предупреждение про внутренние RGB-строки. С. 21–23 о сведении. [С. 28–29](https://archive.org/download/SonyPVM20M220M4ServiceManual/Sony%20PVM%2020M2_%20-%2020M4_%20Service%20Manual.pdf#page=28), рис. 5-2…5-4, таблицы 5-3 и 5-4 о границах изображения |
| Sony, *PVM-M Series*, 1997, V-10730. [Каталог на сайте Artisan Technology Group](https://www.artisantg.com/info/sony_pvm_14m2u_datasheet_2016218115534.pdf#page=3) | В развороте Specification сопоставить шаг, тип люминофора, видимый размер, Resolution и Frequency response. У каталога есть дополнительные страницы архива |
| Canon, *HD Video Camera Recorder XL H1S / XL H1A*, DIM-870, издание NTSC. [PDF производителя](https://gdlp01.c-wss.com/gds/7/0300001017/01/xlh1s-h1a-nim-en.pdf#page=78) | С. 78, Clear Scan, и таблица меню на с. 134. Диапазон относится к данной версии камеры |

## Конструкция и разрешение

| Публикация | Где искать |
| --- | --- |
| Sony Group History, [Road to the Trinitron](https://www.sony.com/en/SonyInfo/CorporateInfo/History/SonyHistory/2-02.html), т. 2, гл. 2 | История объединения лучей в одном узле, апертурная решётка и стабилизация вольфрамовой проволокой. Историческое описание первой конструкции |
| J. G. van Lent, US Philips, [US4127791A](https://patents.google.com/patent/US4127791A/en), 1978. [Скан патента](https://patentimages.storage.googleapis.com/85/53/06/638ef8c7c67331/US4127791.pdf) | Рис. 1–3 и описание экспонирования люминофора. Вертикальный шаг щелей, перемычки и ширина цветных полос |
| S. Yoshida и соавт., Sony, [US4170785A](https://patents.google.com/patent/US4170785A/en), 1979. [Скан патента](https://patentimages.storage.googleapis.com/4a/51/58/9a6839a9a04407/US4170785.pdf) | Вводный обзор и временные диаграммы модуляции скорости луча. Подтверждает принцип повышения резкости. Для конкретного телевизора сверять с его схемой |
| Analog Devices, [Bandwidth Versus Video Resolution](https://www.analog.com/en/resources/technical-articles/bandwidth-versus-video-resolution.html), 22.07.2002 | Определение TVL и связь полосы со структурой растра. В [нашем расчёте](../research/crt/beam.md) явно выбраны 52 мкс и отношение сторон 4∶3 |

## Измерение света

| Публикация | Где искать |
| --- | --- |
| E. Samei и соавт., *Assessment of Display Performance for Medical Imaging Systems*, AAPM TG18, 2005. [Карточка AAPM](https://www.aapm.org/pubs/reports/detail.asp?docid=153) · [Резюме в Medical Physics](https://doi.org/10.1118/1.1861159) · [Полный отчёт OR 03](https://www.aapm.org/pubs/reports/OR_03.pdf) | § 2.3.1.1 и рис. 3–4 о трубке. [Рис. 9](https://www.aapm.org/pubs/reports/OR_03.pdf#page=27) о движущемся пятне. [§ 4.7, рис. 51 и формула (18)](https://www.aapm.org/pubs/reports/OR_03.pdf#page=114) о рассеянии. С. 122 PDF о выгорании. Пороги приёмки относятся к медицинским дисплеям |
| D. H. Brainard, D. G. Pelli, T. Robson, *Display Characterization*, Encyclopedia of Imaging Science and Technology, Wiley, 2002, с. 172–188. [Авторская копия в UPenn](https://color2.psych.upenn.edu/brainard/characterize.pdf) | Формула (1) о спектрах, с. 176 о независимости, с. 179 и далее о степенной модели и нарушениях допущений |
| A. J. Woods, S. S. L. Tan, *Characterising Sources of Ghosting in Time-Sequential Stereoscopic Video Displays*, Proc. SPIE 4660. [PDF Curtin University](https://cmst.curtin.edu.au/wp-content/uploads/sites/4/2016/05/2002-09.pdf) | § 2.1.1, рис. 1–2 о спектрах. [§ 2.1.2, рис. 3](https://cmst.curtin.edu.au/wp-content/uploads/sites/4/2016/05/2002-09.pdf#page=4) о фотодиодном измерении на интервале 0…500 мкс. Следующий раздел уже посвящён очкам |
| M. G. Kuhn, *Optical Time-Domain Eavesdropping Risks of CRT Displays*, IEEE Symposium on Security and Privacy, 2002, с. 3–18. [Авторская копия в Кембридже](https://www.cst.cam.ac.uk/~mgk25/ieee02-optical.pdf#page=3) | Использованы только данные о люминофорах. С. 3 PDF о семействе P22. С. 5–7, формулы (8)–(10) и рис. 2–4. [Наш график](../research/crt/decay.svg) рассчитан по (8), включая интеграл по времени |
