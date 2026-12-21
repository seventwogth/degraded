# Аналоговая электроника и телекамеры

[Библиотека](README.md) · [Видеотракт](../research/electronics/video.md) · [Телекамеры](../research/electronics/cameras.md) · [Паспорта датчиков и испытания объективов](camera.md) · [Модели компонентов](../research/electronics/models.md)

## Синхронизация и усиление в 2УСЦТ

[Две петли развёртки](../research/electronics/line-sync.md) · [Фильтр АРУ](../research/electronics/gain.md) · [Ошибка времени на выходе магнитофона](../research/magnetic/time-base.md)

| Публикация | Где проверять |
| --- | --- |
| Д. Р. Бухман и соавт. [2УСЦТ, МРБ 1126, 1988](crt.md) · [Архив DjVu](https://publ.lib.ru/ARCHIVES/M/%27%27Massovaya_radiobiblioteka%27%27_%28seriya%29/Massovaya_radiobiblioteka,v.1126.%281988%29.%5Bdjv%5D.zip) | С. 16–17, рис. 2.4 для МРК-1-1/2, с. 20–21, рис. 2.5 для МРК-1-3/4. Номиналы по скану, описание на с. 14–15, 18–19, 22–23. С. 34–35, рис. 3.2, цепь от базы 7VT1 до строчного трансформатора |
| О. М. Артюхов, [Новые цветные телевизоры](https://vidachestvo.ru/%D0%A1%D0%BB%D1%83%D0%B6%D0%B5%D0%B1%D0%BD%D0%B0%D1%8F%3ARedirect/file/%D0%A2%D0%B5%D1%85%D0%BD%D0%B8%D0%BA%D0%B0_%D0%BA%D0%B8%D0%BD%D0%BE_%D0%B8_%D1%82%D0%B5%D0%BB%D0%B5%D0%B2%D0%B8%D0%B4%D0%B5%D0%BD%D0%B8%D1%8F_1985_%E2%84%962.pdf#page=27). «Техника кино и телевидения», 1985, № 2, с. 22–29. Архив журнала | С. 25–26, различия МРК-1 и МРК-2, место установки узла синхронизации. Для позиционных обозначений на поздних платах нужна схема соответствующей модификации |
| А. В. Нефедов, А. И. Аксенов. [Элементы схем бытовой радиоаппаратуры. Микросхемы. Часть 2](https://www.computer-museum.ru/books/radio/mrb1207.pdf). Радио и связь, 1995, МРБ 1207. Скан в Виртуальном компьютерном музее | [С. 140–141, рис. 2.56](https://www.computer-museum.ru/books/radio/mrb1207.pdf#page=141), К174УР5, условия измерения АРУ и блокировка. [С. 167–170](https://www.computer-museum.ru/books/radio/mrb1207.pdf#page=168), рис. 2.74 и [2.75](https://www.computer-museum.ru/books/radio/mrb1207.pdf#page=170), К174ХА11, типовое включение, ключ S, задержки между фронтами и полоса захвата |
| В. Ф. Кондратьев, [Декодеры ПАЛ в системе VHS](https://djvu.online/file/pxoPCXdk9XFc5). Минск, Вышэйшая школа, 1993, ISBN 5-339-00937-8. Скан и распознанный текст | С. 4–5, согласование уровня на 75 Ом, поведение верхней части кадра, переключение вывода 11 К174ХА11. Качественное описание наблюдений |
| SGS-Thomson, [TDA2593, Synchro and Horizontal Deflection Control for Color TV Set](https://pe2bz.philpem.me.uk/pdf%20on%20typenumber/T/TDA2593.pdf#page=4), сентябрь 1993. Архивная копия | С. 4, пороги генератора, ток заряда, сопротивление вывода 12, длительность внутреннего импульса. С. 5, схема двух петель с выходным каскадом |
| Philips Semiconductors, [TDA2595, Horizontal combination](https://ardent-tool.com/datasheets/Philips_TDA2595.pdf#page=2), март 1987. Архивная копия | С. 2 и [7](https://ardent-tool.com/datasheets/Philips_TDA2595.pdf#page=7), переключение внешних цепей или тока фазового детектора. Цоколёвка и параметры отличаются от TDA2593 |

## От видеовхода до нагрузки

| Публикация | Где проверять |
| --- | --- |
| Analog Devices, [Basic Linear Design, гл. 8, Analog Filters](https://www.analog.com/media/en/training-seminars/design-handbooks/Basic-Linear-Design/Chapter8.pdf#page=92) | § 8.6, рис. 8.66, печатная с. 8.88. Однополюсная цепь, передаточная функция и частота среза. Для параллельной нагрузки уравнения нужно составить заново |
| Texas Instruments, [THS7313, SLOS483, ноябрь 2005](https://www.ti.com/lit/ds/symlink/ths7313.pdf#page=23) | С. 22–23, токи фиксации вершины синхроимпульса. [С. 25–26](https://www.ti.com/lit/ds/symlink/ths7313.pdf#page=25), разные способы включения выходного конденсатора и коррекция SAG |
| J. Munson, F. Cox, Linear Technology, [Video Circuit Collection, AN57, январь 1994, файл an57fa](https://www.analog.com/media/en/technical-documentation/application-notes/an57fa.pdf#page=12). Архив Analog Devices | С. AN57-12, рис. 22 и табл. 1. Регулируемый усилитель на LT1228, три пары значений входного напряжения и управляющего тока с ошибками цветности |
| Analog Devices, [AD8001, 800 MHz, 50 mW Current Feedback Amplifier, Rev. D](https://www.analog.com/media/en/technical-documentation/data-sheets/AD8001.pdf#page=10) | С. 10–11, влияние сопротивления обратной связи и монтажа. [С. 12, рис. 11](https://www.analog.com/media/en/technical-documentation/data-sheets/AD8001.pdf#page=12), отдельные выходные резисторы, одна и две нагрузки |

Смежные документы в библиотеке — [LM1881 и методика измерений Tektronix](receivers.md), [выход AD725 и согласование линии MAX442](colour-tv.md).

## Передающая трубка и считывание ПЗС

| Публикация | Где проверять |
| --- | --- |
| C. B. B. Wood, BBC Research Department, [The Measured Performance of Plumbicon Camera Tubes, T-126, 1964/19](https://downloads.bbc.co.uk/rd/pubs/reports/1964-19.pdf#page=15). На титуле ноябрь 1963 года | § 3.4, с. 11–12, рис. 7. Синхронизация светового импульса с лучом, остаток по полям, оговорка о единственном красночувствительном образце |
| D. R. Morse, C. B. B. Wood, BBC, [Visit to N. V. Philips Gloeilampenfabrieken, Eindhoven, 15th to 17th January 1964, A-082, 1964/10](https://downloads.bbc.co.uk/rd/pubs/reports/1964-10.pdf#page=12) | § 3.1, с. 12–13 PDF. Обсуждение с Philips роли тока мишени и напряжения в двух механизмах инерции. Отчёт о встрече дополняет измерения Вуда |
| ON Semiconductor, [KAI-0330/D, Rev. 4, август 2015](https://www.onsemi.com/download/data-sheet/pdf/kai-0330-d.pdf#page=2) | Табл. 1, рис. 3 и [табл. 8–9](https://www.onsemi.com/download/data-sheet/pdf/kai-0330-d.pdf#page=8) о чувствительности, полосе и шуме. [Рис. 11](https://www.onsemi.com/download/data-sheet/pdf/kai-0330-d.pdf#page=14) — внешняя нагрузка на 2N3904. Перед титулом есть дополнительная страница onsemi |
| onsemi, [2N3904/D, NPN General Purpose Amplifier, Rev. 3, октябрь 2024](https://www.onsemi.com/download/data-sheet/pdf/2n3904-d.pdf#page=2) | С. 2, таблица Electrical Characteristics. Условия измерения усиления по току, насыщения и ёмкостей. Это один вариант транзистора, производитель детали на плате камеры не установлен |
| ON Semiconductor, [KAI-0340/D, Rev. 4, февраль 2017](https://www.onsemi.com/download/data-sheet/pdf/kai-0340-d.pdf#page=4) | Рис. 2 и текст ниже — порядок пикселей, два канала, выбор 22 закрытых столбцов. [Рис. 32–33](https://www.onsemi.com/download/data-sheet/pdf/kai-0340-d.pdf#page=38) — тактовые драйверы и демпфирующие резисторы |
| Analog Devices, [AD9845A, Complete 12-Bit 30 MSPS CCD Signal Processor, Rev. 0](https://www.analog.com/media/en/technical-documentation/obsolete-data-sheets/1670286AD9845A.pdf#page=9). Архив снятых с производства изделий | Рис. 5–6 и [с. 17](https://www.analog.com/media/en/technical-documentation/obsolete-data-sheets/1670286AD9845A.pdf#page=17). Времена выборок SHP и SHD, привязка к тёмным пикселям и регулировка усиления |

## Шум, температура и срок службы

| Публикация | Где проверять |
| --- | --- |
| Nippon Chemi-Con, [Judicious Use of Aluminum Electrolytic Capacitors, E1001A, 2026](https://www.chemi-con.co.jp/products/relatedfiles/capacitor/catalog/al-technote-e.pdf#page=4) | §§ 2.1–2.2, рис. 7 и 14–16. Температура, частота, ESR. [§§ 5.1–5.3](https://www.chemi-con.co.jp/products/relatedfiles/capacitor/catalog/al-technote-e.pdf#page=7), границы правила 10 °C, нагрев токами нескольких частот |
| Analog Devices, [MT-047, Op Amp Noise, Rev. 0, октябрь 2008](https://www.analog.com/media/en/training-seminars/tutorials/MT-047.pdf#page=2) | С. 1–3. Входные источники напряжения и тока, тепловой шум сопротивлений и дробовой шум |
| Analog Devices, [MT-048, Op Amp Noise Relationships, Rev. 0, октябрь 2008](https://www.analog.com/media/en/training-seminars/tutorials/MT-048.pdf#page=4) | С. 4–5, рис. 4. Интегрирование спектральной плотности, эквивалентная шумовая полоса однополюсного фильтра |

## Методы расчёта

| Публикация | Где проверять |
| --- | --- |
| C. W. Ho, A. E. Ruehli, P. A. Brennan, [The Modified Nodal Approach to Network Analysis](https://cseweb.ucsd.edu/classes/fa04/cse245/Reading/MNA.pdf). IEEE Transactions on Circuits and Systems, т. 22, № 6, июнь 1975, с. 504–509. Скан в учебном архиве UC San Diego | С. 504–506, рис. 1–2, табл. I. Неизвестные токи отдельных ветвей, узловые напряжения и вклады элементов в уравнения |
| L. W. Nagel, [SPICE2: A Computer Program to Simulate Semiconductor Circuits](https://www2.eecs.berkeley.edu/Pubs/TechRpts/1975/9602.html), UC Berkeley, ERL-M520, 9 мая 1975. [Скан университета](https://www2.eecs.berkeley.edu/Pubs/TechRpts/1975/Archive/ERL-m-520.pdf) | § 3.12, постановка уравнений. [§ 5.1](https://www2.eecs.berkeley.edu/Pubs/TechRpts/1975/Archive/ERL-m-520.pdf#page=126), итерации Ньютона. [§§ 6.4–6.10](https://www2.eecs.berkeley.edu/Pubs/TechRpts/1975/Archive/ERL-m-520.pdf#page=177), устойчивость, локальная ошибка и интегрирование |
| H. Vogt, G. Atkinson, D. Warning, P. Nenzi, [Ngspice User’s Manual, версия 46, 31 марта 2026](https://ngspice.sourceforge.io/docs/ngspice-46-manual.pdf) | С. 98, временные шумовые источники. §§ 7.2.1 и 7.3.3, модели диода и транзистора. [§ 11.3.4](https://ngspice.sourceforge.io/docs/ngspice-46-manual.pdf#page=326) и [§ 11.3.10](https://ngspice.sourceforge.io/docs/ngspice-46-manual.pdf#page=331), спектр шума, начальные условия и максимальный шаг |

## Прогрев и наработка

[Sun и соавт., A Degradation Model of Aluminum Electrolytic Capacitors for LED Drivers, EuroSimE 2015](https://www.lamar.edu/engineering/_files/documents/mechanical/dr.-fan-publications/2015/Sun_061_EuroSimE_2015_degradation.pdf#page=3). С. 2–4, табл. I, рис. 5 и 7. Условия и примерные значения для одного типа без указания серии сверены по изображениям страниц. [Расчёт фона](../research/electronics/supply.md) использует также [THS7313, с. 3–4](https://www.ti.com/lit/ds/symlink/ths7313.pdf#page=4), строку +PSRR. Частотная зависимость приведена на с. 12.
