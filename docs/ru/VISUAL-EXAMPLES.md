# Три примера для Spark

[Оглавление](README.md) · [English](../en/VISUAL-EXAMPLES.md) · [SDK](SDK.md)

Скопируйте каталоги [counter](../../examples/counter/project.json), [icons](../../examples/icons/project.json) и [text-layout](../../examples/text-layout/project.json) из `<prefix>/share/FlintIgniteSDK/examples/` в одну рабочую папку. Сохраните все файлы, включая PNG и сценарии. Откройте терминал в этой папке. Добавьте `<prefix>/bin` в PATH или замените `ignite` на `python "C:\SDK\bin\ignite"` в PowerShell, указав свой путь.

## Icons

Этот пример работает без Lua. Слева направо видны палитровое изображение INDEX8, маска A4 в акцентном цвете темы и изображение RGB565+A8. Сравните номера ресурсов 100, 101 и 103 в [проекте](../../examples/icons/project.json) с узлами `image` в описании экрана.

```sh
ignite build icons/project.json icons.ignit
ignite run icons.ignit --image icons.ppm
```

![Три изображения FLIM на одном экране](../en/icons-example.png)

## Counter

Нужна сборка с Lua. [Сценарий](../../examples/counter/scenario.json) дважды нажимает кнопку, ждёт повторной записи и перезагружает симулятор. В итоговом кадре `Count: 2` и `Restored`. Сравните обработчики `press` и `timer` в [main.lua](../../examples/counter/main.lua).

```sh
ignite build counter/project.json counter.ignit
ignite run counter.ignit --scenario counter/scenario.json --image counter.ppm
```

![Счётчик после перезагрузки](../en/counter.png)

## Text Layout

Нужна сборка с Lua. Два нажатия в [сценарии](../../examples/text-layout/scenario.json) заменяют длинную фразу короткой и возвращают исходную. В верхней рамке текст переносится по словам, в средней обрезается с многоточием, в нижней длинная строка без пробелов занимает три строки и заканчивается многоточием. Сравните `overflow` в [проекте](../../examples/text-layout/project.json).

```sh
ignite build text-layout/project.json text-layout.ignit
ignite run text-layout.ignit --scenario text-layout/scenario.json --image text-layout.ppm
```

![Перенос текста и многоточие](../en/text-layout.png)

Откройте файлы PPM в просмотрщике изображений. Каждый запуск сценария использует чистое временное хранилище.
