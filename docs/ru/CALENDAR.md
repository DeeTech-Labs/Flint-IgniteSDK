# Календарь FlinT Spark

[Оглавление](README.md) · [English](../en/CALENDAR.md)

Установите пакет `flint.calendar` через Ignite Hub в Flare и откройте
**Calendar** в меню приложений. Сначала откроется текущий месяц.

Чтобы добавлять и изменять события на часах, откройте встроенное приложение [«События»](SYSTEM-CALENDAR.md).

![Календарь с выделенным 29 февраля 2024 года](../../examples/calendar/ru.png)

## Просмотр месяца

- Нажмите стрелку слева или справа, чтобы перейти на месяц назад или вперёд.
  Год меняется автоматически. Для отмены уведите палец с кнопки до отпускания.
- Нажмите **Сегодня** или заголовок месяца, чтобы вернуться к текущей дате.
  Дата на кнопке показана в формате день.месяц.
- Неделя начинается в понедельник. Суббота и воскресенье выделены фоном.
  Красная метка показывает сегодняшний день только в текущем месяце.
- В полночь метка переходит на новый день. Если открыт другой месяц,
  календарь сохраняет его на экране. Для возврата к часам проведите вверх
  от нижнего края.

Можно просматривать годы с 1 по 9999 по григорианскому календарю.
События и напоминания не отображаются. Текущий Lua API не предоставляет
доступ к календарным событиям.

## Если время не задано

![Запрос синхронизации времени](../../examples/calendar/ru-unset.png)

Синхронизируйте время в Flare. Открытый календарь повторяет проверку раз
в пять секунд и сам покажет месяц. Если выделена соседняя дата, проверьте
смещение UTC в настройках Spark. Календарь использует системное время
и это смещение. После изменения настройки нажмите **Сегодня** для немедленного
обновления или подождите до минуты.

## Сборка и проверка

После установки SDK исходники и сценарий находятся в
`share/FlintIgniteSDK/examples/calendar/` под каталогом установки.
Сборка с Lua также включает готовый пакет `sample.ignit`.

Установите [SDK с Lua и Pillow](APP-QUICKSTART.md). В Linux выполните из
корня репозитория следующие команды.

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --target ignite-check ignite-run calendar_tests --parallel 1
python3 tools/ignite.py build examples/calendar/project.json build/calendar.ignit --validator build/debug/ignite-check
python3 tools/ignite.py run build/calendar.ignit --runner build/debug/ignite-run --scenario examples/calendar/scenario.json --image build/calendar.ppm
python3 tools/ignite.py run build/calendar.ignit --runner build/debug/ignite-run --time 12:34 --locale ru --image build/month.ppm
ctest --test-dir build/debug -R '^calendar$' --output-on-failure
```

Для установки выберите `build/calendar.ignit`. Сценарий CLI показывает
экран до синхронизации. Вторая команда `run` показывает январь 2025 года.
Тест `calendar` устанавливает пакет в локальный Core, задаёт время, смещение
и язык, отправляет касания и повороты энкодера и сверяет сетки за 400 лет
с Python `calendar`. Если в очереди несколько команд, календарь выполняет
их по порядку и обновляет сетку один раз на следующем такте.
Иллюстрации выше сняты
в штатном рендерере из кадров `2.ppm` и `1.ppm` в
`build/debug/calendar-previews/`. Проверьте отклик сенсора и читаемость
на физическом экране отдельно.

[Проект](../../examples/calendar/project.json) ·
[Логика](../../examples/calendar/main.lua) ·
[Лицензия подмножества Lato](../../examples/calendar/Lato-LICENSE.txt)
