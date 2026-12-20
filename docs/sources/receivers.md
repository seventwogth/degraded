# Приёмники и измерения

[Библиотека](README.md) · [Синхронизация и цвет](../research/devices/sync-and-colour.md) · [Диагностика артефактов](../artifacts/video/atlas.md)

## От стеклянной линии задержки до цифрового декодера

| Документ и публикация | Что сверять |
| --- | --- |
| F. Th. Backers, *A delay line for PAL colour television receivers*. Philips Technical Review, т. 29, № 8/9, 1968, с. 243–251. [Скан статьи в архиве PEARL](https://pearl-hifi.com/06_Lit_Archive/02_PEARL_Arch/Vol_16/Sec_53/Philips_Tech_Review/PTechReview-29-1968-243.pdf) | [С. 246](https://pearl-hifi.com/06_Lit_Archive/02_PEARL_Arch/Vol_16/Sec_53/Philips_Tech_Review/PTechReview-29-1968-243.pdf#page=4) о групповой задержке и внутренних отражениях. [С. 250, табл. I](https://pearl-hifi.com/06_Lit_Archive/02_PEARL_Arch/Vol_16/Sec_53/Philips_Tech_Review/PTechReview-29-1968-243.pdf#page=8) о допусках конкретного изделия при 25 °C |
| Philips Semiconductors, **TDA4665**, *Baseband delay line*. Product specification, 17.12.1996. [Архивная копия PDF](https://www.nikom.biz/pdf/TDA4665_PHI.pdf) · [Текстовая копия DTSheet](https://dtsheet.com/doc/198197/philips-tda4665) | С. 2–3. Две линии на переключаемых конденсаторах, тактирование и сложение цветоразностных сигналов |
| Texas Instruments, **LM1881**, *Video Sync Separator*. SNLS384G, июнь 2015. [Страница TI](https://www.ti.com/product/LM1881) · [PDF TI](https://www.ti.com/lit/ds/symlink/lm1881.pdf#page=7) | С. 4 и § 7.3, с. 7–10. Порог компаратора, интегратор, определение поля, окно задней площадки. § 7.3.1 и [рис. 8](https://www.ti.com/lit/ds/symlink/lm1881.pdf#page=12) — [фильтр ветви синхронизации](../research/electronics/video.md) |
| Analog Devices, **ADV7181**, *Multiformat SDTV Video Decoder*, Rev. B. [Страница производителя](https://www.analog.com/en/products/adv7181.html) · [PDF Analog Devices](https://www.analog.com/media/en/technical-documentation/data-sheets/ADV7181.pdf) | [С. 18](https://www.analog.com/media/en/technical-documentation/data-sheets/ADV7181.pdf#page=18) о статусе захвата, [с. 27–28](https://www.analog.com/media/en/technical-documentation/data-sheets/ADV7181.pdf#page=27) о фильтрах, [с. 34](https://www.analog.com/media/en/technical-documentation/data-sheets/ADV7181.pdf#page=34) о подавлении цвета. Для ссылок на регистры важна именно модель ADV7181 без буквенного суффикса |

## Измерительные сигналы

| Документ и публикация | Что сверять |
| --- | --- |
| Tektronix, *PAL Systems Television Measurements*, 25W-7075-3, 09/1999. [PDF Tektronix](https://download.tek.com/document/25W_7075_3.pdf) | С. 15–16 о фазе SCH, с. 19–22 о модулированных импульсах, с. 42–49 о дифференциальной фазе и усилении |
| Analog Devices, *Visual Impact of Video Parameters in Video Systems, Part 2 — The Effect of Chrominance-to-Luminance Delay*. [Оригинальная статья](https://www.analog.com/en/resources/design-notes/2022/07/21/08/24/visual-impact-of-video-parameters-in-video-systemspart-2.html) | Измерение несовпадения Y/C и визуальный пример задержки 300 нс. Полезно сопоставить с методикой Tektronix |
