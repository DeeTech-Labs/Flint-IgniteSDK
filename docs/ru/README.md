# Документация FlinT Ecosystem

Русский — канонический язык. [English](../en/INDEX.md) · [IgniteSDK](../../README.md).

[Экраны Spark, жесты и вёрстка](UI-LAYOUT.md) — навигация, настройки, службы, отступы у скруглений и проверка текста.

[Будильники](ALARMS.md) — местное время, дни недели, отсрочка и системный сигнал.

[Отсчёт](SYSTEM-TIMER.md) работает в фоне и позволяет повторить интервал после сигнала.

[События](SYSTEM-CALENDAR.md) — встроенный календарь на 16 местных событий.

Этот индекс принадлежит SDK: общие API, permissions и форматы описываются здесь;
прошивка и desktop UI — в своих проектах. Межрепозиторные ссылки проверяются по
локальным checkout; это не подтверждение публикации этих страниц на GitHub.

## Выберите маршрут

| Аудитория | Начать | Затем | Проверить результат |
| --- | --- | --- | --- |
| Пользователь устройства | [Настройка и ежедневные операции](https://github.com/DeeTech-Labs/Flint-Flare/blob/main/docs/ru/USER-GUIDE.md) | [Recovery OS](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/ru/getting-started/device-use.md) | Устройство совместимо, пакет установлен, состояние прав подтверждено |
| Разработчик Ignite | [Первое приложение](APP-QUICKSTART.md) | [Lua API](LUA-API.md), [датчики](SENSORS.md), [службы](BACKGROUND-SERVICES.md) | Validator и сценарий завершаются с кодом 0 |
| Разработчик OS/модулей | [Сборка OS](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/ru/getting-started/building.md) | [Добавление модуля](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/ru/development/extending.md), [границы SDK](PLATFORM-GUIDE.md) | Host/tooling tests и ESP32-S3 build; физические проверки отдельно |
| Разработчик Flare | [Сборка](https://github.com/DeeTech-Labs/Flint-Flare/blob/main/docs/ru/BUILD.md) | [Добавление функции](https://github.com/DeeTech-Labs/Flint-Flare/blob/main/docs/ru/DEVELOPMENT.md) | CTest, QML smoke и нужные session tests |
| Контрибьютор | [CONTRIBUTING](../../CONTRIBUTING.md) | Выберите проект и минимальный набор проверок | Diff, changelog, RU/EN, воспроизведение и честный отчёт |

## Учебные маршруты

1. Подготовьте инструменты по руководству [Первое приложение](APP-QUICKSTART.md).
2. Соберите [Hello World](HELLO-WORLD.md) и измените приветствие. Пример работает без Lua.
3. В сборке с Lua откройте [Шаги Ignite](MULTI-SCREEN.md). Перейдите из списка к подробностям и вернитесь к выделенной строке.
4. Сравните снимки [Counter, Icons и Text Layout](VISUAL-EXAMPLES.md) со своими кадрами. Для Icons достаточно сборки без Lua.

## Решение задач

- [Циферблаты Spark](WATCHFACES.md) — галерея, установка и выбор главного экрана.
- [Пример Calendar](CALENDAR.md) — просмотр месяцев, текущая дата и синхронизация времени.
- Пример [Timer](TIMER.md) — интервалы, пауза и автоматический повтор в открытом приложении.
- [Об устройстве](DEVICE-INFO.md) — профиль устройства, сборка и режим питания.
- [Заметки](NOTES.md) — короткие записи с вводом на часах.
- [Мировое время](WORLD-CLOCK.md) — три дополнительных смещения UTC.
- [Секундомер](STOPWATCH.md) — замер, круги и сохранение результата.
- [Ресурсы и иконки](FLIM.md): подготовка PNG/SVG/шрифтов на компьютере.
- [Датчики](SENSORS.md): subscriptions, freshness, диагностика и отсутствие оборудования.
- [UI + service](BACKGROUND-SERVICES.md): отдельные VM, IPC, сохранение и autostart.
- [Калькулятор Spark](CALCULATOR.md) — ввод чисел, точность и исправление ошибок.
- [PC Monitor](PC-MONITOR.md): отдельная политика данных компьютера.

## Справочники и объяснения

- [Lua API](LUA-API.md), [сгенерированный registry](REGISTRY.md): наличие имени не означает backend.
- [SDK и инструменты](SDK.md), [архитектура и форматы](ARCHITECTURE.md), [Companion Demand](COMPANION.md).
- [Как расширять платформу](PLATFORM-GUIDE.md): owning files, lifecycle, доверие и проверки.
- [Лицензии](LICENSING.md), [измерения FLIM](FLIM-BENCHMARK.md): результаты привязаны к описанной версии.

## Уровни подтверждения

Текущий контракт — `0x20261115`, манифест FLM3, FLIM v2. Пакеты для предыдущих
контрактов нужно пересобрать. Версия 1 API, пакета и Companion сама по себе
не гарантирует совместимость. Установленные несовместимые данные сохраняются.
См. профиль [FlinT Spark](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/ru/hardware/spark.md) и [совместимость с Flare](COMPANION.md).
Потребление тока, работу DMA, расход стека, сохранность данных при сбоях питания
и задержки USB/BLE проверяйте на устройстве.
