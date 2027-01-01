# Циферблаты FlinT Spark

[Индекс](README.md) · [English](../en/WATCHFACES.md)

Каждый циферблат устанавливается отдельным пакетом Ignite. На снимках из Core
местное время 23:59, 29 февраля 2024 года. В таблице они идут слева направо
по рядам. Нажмите на название, чтобы открыть исходник.

![Восемь циферблатов на экране 280×240](../watchfaces.png)

| Циферблат | Что видно на экране |
| --- | --- |
| [Ember](../../examples/face-ember/project.json) | Крупные тёмные цифры на оранжевом фоне и знак FlinT |
| [Mono](../../examples/face-mono/project.json) | Светлый фон, чёрные цифры и контрастная полоса даты |
| [Terminal](../../examples/face-terminal/project.json) | Зелёные строки даты и времени в стиле командной строки |
| [Essential](../../examples/face-essential/project.json) | Только время на чёрном фоне |
| [Midnight](../../examples/face-midnight/project.json) | Компактные цифры и полумесяц на тёмно-синем фоне |
| [Dusk](../../examples/face-dusk/project.json) | Закат над озером, под ним время и дата |
| [Pulse](../../examples/face-pulse/project.json) | Цифры с двухцветной тенью |
| [Dashboard](../../examples/face-dashboard/project.json) | Профиль устройства, код языка и смещение относительно UTC в минутах |

Полумесяц, закат и узоры служат украшением. Все циферблаты получают местное
время от системы через `${time.read}` в формате ЧЧ:ММ. Настройка «Секунды»
относится к штатному циферблату. Если Core ещё не знает время, вы увидите
`--:--`. Кроме Essential, все показывают через `${time.date}` подсказку
«Задайте время во Flare» вместо даты. Синхронизируйте время во Flare.
При расхождении на целые часы проверьте смещение UTC в настройках.

## Установка и выбор

1. Возьмите файл `.ignit` нужного циферблата из совместимой сборки SDK.
   Например, для Ember это `build/docs-sdk/generated/examples/face-ember/sample.ignit`.
2. Подключите часы к Flare, проверьте совместимость и установите файл через
   Ignite Hub. В меню «Приложения» откройте циферблат по названию.
3. Чтобы видеть циферблат при возврате домой, назначьте его компонент
   `main` на роль часов (`clock`) в клиенте с поддержкой выбора ролей.
   Для Ember цель — `flint.face.ember/main`. Для возврата к штатным часам
   выберите `system.clock/main`. Установка сама по себе сохраняет прежний выбор.

Все восемь пакетов используют `ui.render` и `time.read`. Dusk дополнительно
читает свой пейзаж через `ui.resources`. Dashboard использует `system.info`,
`system.locale.read` и `system.settings.read`. Все эти разрешения автоматические.

## Сборка и предпросмотр на компьютере

Подготовьте [окружение SDK](APP-QUICKSTART.md). Из корня SDK выполните
следующие команды для Linux с Python 3 и Pillow.

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
cmake -S . -B build/docs-sdk -DCMAKE_BUILD_TYPE=Debug
cmake --build build/docs-sdk --target ignite-check watchface_tests --parallel 1
ctest --test-dir build/docs-sdk -R '^watchfaces$' --output-on-failure
```

CMake собирает все пакеты при настройке. Тест устанавливает их в локальное
хранилище Core и сохраняет кадры в `build/docs-sdk/watchface-previews/<имя>/`.
Откройте `unset-ru.ppm` или `unset-en.ppm` до синхронизации, `before.ppm`
и `after.ppm` для перехода через полночь, `offset.ppm` после смены смещения.
Кадр `rtc-unavailable.ppm` показывает запуск после перезагрузки, когда
часы реального времени недоступны. Тест проверяет рендерер SDK.
Читаемость на физическом дисплее проверьте отдельно.
