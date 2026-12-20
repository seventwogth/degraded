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
| Martin Bruchanov, [Image Communication on Short Waves](https://www.sstv-handbook.com/), [глава 4, Formats of Slow-Scan TV Transmission, PDF](https://www.sstv-handbook.com/download/sstv_04.pdf) | § 4.2.3, рис. 4.5. Порядок цветовых проходов и развёртка строки Martin M1. См. [изображение через звук](../engine.md#cross) |
