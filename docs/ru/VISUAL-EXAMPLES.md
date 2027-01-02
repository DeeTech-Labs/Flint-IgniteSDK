# Шесть примеров для Spark

[Оглавление](README.md) · [English](../en/VISUAL-EXAMPLES.md) · [SDK](SDK.md)

Скопируйте нужные каталоги примеров из `<prefix>/share/FlintIgniteSDK/examples/` в одну рабочую папку. Сохраните все файлы, включая PNG и сценарии. Откройте терминал в этой папке. Добавьте `<prefix>/bin` в PATH или замените `ignite` на `python "C:\SDK\bin\ignite"` в PowerShell, указав свой путь.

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

## Sensors

Для [Sensors](../../examples/sensors/project.json) нужна сборка с Lua. Пока показаний нет, экран выводит `unavailable` и `Waiting for reading`. [Сценарий](../../examples/sensors/scenario.json) выдаёт разрешение на чтение температуры. Первая выборка симулятора даёт 23.5 °C и статус `OK (0)`.

При нажатии приложение читает последнюю доступную выборку из кэша. После отзыва разрешения чтение возвращает `Permission denied (5)`. Заголовок `Last reading (°C)` обозначает последнее успешное показание. Оно сохраняется при ошибках чтения и подписки, в том числе при недоступном источнике `Unavailable (7)`. Сценарий проверяет 23.5 сразу после отказа и через пять секунд. `Drops: 0` означает, что уведомления не терялись.

Версия 3 автоматически возобновляет показания после возврата разрешения, даже если оба изменения произошли между тактами. Каждое уведомление отодвигает проверку на шесть секунд (пять секунд между измерениями и секунда на доставку). Если уведомлений нет, приложение снимает прежнюю подписку или получает ответ об устаревшем идентификаторе, затем запрашивает новую. При отказе в доступе оно повторяет попытку раз в секунду. В тесте установленного SDK следующее показание симулятора — 31.5 °C со статусом `OK (0)` без нажатия и перезапуска.

```sh
ignite build sensors/project.json sensors.ignit
ignite run sensors.ignit --component main --scenario sensors/scenario.json --image sensors.ppm
```

![Температура и код ошибки после отзыва разрешения](../en/sensors.png)

## Thermometer Service

В сборке с Lua запустите [приложение](../../examples/thermometer-service/main.lua) с [сценарием](../../examples/thermometer-service/scenario.json). Компонент `main` показывает общие данные пакета. Фоновая служба [worker](../../examples/thermometer-service/service.lua) получает температуру и влажность, записывает их в общее состояние и продолжает работу при приостановке приложения. Сценарий проверяет отказ в запуске без разрешения, выдаёт разрешения и запускает службу. После отзыва доступа к температуре экран сохраняет последние значения 23.5 °C и 45 % со статусом `permission denied`. В конце служба остановлена.

```sh
ignite build thermometer-service/project.json thermometer-service.ignit
ignite run thermometer-service.ignit --component main --scenario thermometer-service/scenario.json --image thermometer-service.ppm
```

![Последние показания и отказ в доступе](../en/thermometer-service.png)

## PC Monitor

[Проект](../../examples/pc-monitor/project.json) работает без Lua. В автономном симуляторе нет данных Companion, поэтому под заголовком отображается прочерк. Команды используют только локальный рендерер. Для передачи показателей CPU и RAM нужны отдельные разрешения, описанные в [руководстве PC Monitor](PC-MONITOR.md).

```sh
ignite build pc-monitor/project.json pc-monitor.ignit
ignite run pc-monitor.ignit --component main --image pc-monitor.ppm
```

![PC Monitor без данных Companion](../en/pc-monitor.png)

Откройте файлы PPM в просмотрщике изображений. Каждый запуск сценария использует чистое временное хранилище.
