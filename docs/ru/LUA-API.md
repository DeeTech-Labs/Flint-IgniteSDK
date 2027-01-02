# Lua API: работающие вызовы

[Индекс](README.md) · [English](../en/LUA-API.md) · [Первое приложение](APP-QUICKSTART.md)

Источник поведения — `src/lua_app.cpp`, `src/runtime.cpp`, `src/service_runtime.cpp`
и host bridge Core. Это справочник реализованных вызовов, а не всех имён registry.
Включите `app_api:1` в выбранном component. Для sensors нужен `sensor_api:1`,
для IPC/state — `ipc_api:1`; каждый component объявляет собственные permissions.
Capability API, сконфигурированное оборудование и готовность источника независимы.

## Правила вызова и ошибки

Коды ошибок — integer: 0 означает успех; см. [сгенерированную таблицу](REGISTRY.md).
Неверное количество/тип аргументов, недопустимый timer или превышение sandbox limits
могут завершить callback ошибкой Lua, а не вернуть обычный код. Обрабатывайте
возвращаемый error; `nil` не является показанием нуля. У сервисов нет permission dialog.
Декларация manifest не выдаёт grant. Grants проверяет Core по установленному package,
component и instance; приложение не передаёт доверенную identity.

Sensor operations и state/IPC во время загрузки возвращают `invalid_state`.
Service host operations также заблокированы при load/pause/stop. Foreground может
настроить `schedule` при load, но не должен делать там внешние действия. Для переносимого
кода выполняйте операции в активных callbacks; в service — после `event('start',0)`.

## Обработчики

Lua chunk возвращает table обработчиков. UI обязан содержать `update(dt_ms, pressed)` (пустая функция допустима при schedule0);
Необязательный обработчик `event(kind, value, x, y, pointer, at)` получает ввод, смену фокуса и события жизненного цикла. При App API ввод получает `event`. Таймер вызывает `event('timer', id)`. Для `touch_move` и `touch_up` аргументы `minX, minY, maxX, maxY, minSum, minDiff, maxSum, maxDiff` описывают [границы x, y, x+y и x−y](SDK.md) по всем переданным точкам. Не храните handles после suspend/stop/update/перезапуска.

При открытии модального системного окна Core отменяет каждый активный контакт,
для которого приложение уже получило `touch_down`. В `touch_cancel` проверяйте
`pointer` и сбрасывайте нажатие без выбора. Core удаляет из очереди ещё не
доставленные касания, включая `touch_up`. При потере фокуса или приостановке
сбрасывайте все контакты.

Service: `event('start',0)`, `event('pause',reason)`, `event('resume',0)`,
`event('stop',reason)`, timer, `sensor`, `message`, `state`, `persisted`, `policy`.
`update` появляется только при включённом schedule. [Причины и lifecycle](BACKGROUND-SERVICES.md).
Pause отменяет подписки и timers; resume callback восстанавливает нужный спрос.
Пропущенные периоды не проигрываются неограниченной очередью.

Все callbacks одного tick делят instruction/native budget; это не отдельная квота
для каждого sensor/timer. Input и touch_cancel доставляются раньше sensor events.
Service не получает Scene, focus и UI API. Lua sandbox не открывает стандартные
библиотеки, `require`, `load`, OS/filesystem/network/debug или native pointers.

## Чтение UTF-8

Для приложения или циферблата с Lua укажите `app_api: 1` (`CapAppApi`, 128)
и добавьте к `capabilities` бит `CapUtf8Cursor` (262144). Например, вместо 65
укажите 262209. Без этого бита и в службах функция отсутствует.
Расширение VS Code 0.1.1 добавляет подсказку для этой функции и её подсветку.

`ignite.utf8_next(s, pos)` возвращает строку с одним скалярным значением Unicode
в UTF-8 и индекс следующего байта. Индексы начинаются с 1. Например,
для `"Я!"` позиция 1 даёт `"Я", 3`, позиция 3 даёт `"!", 4`, а `#s + 1` даёт
только `nil`. Составной символ может потребовать нескольких вызовов.

За вызов проверяются только 1–4 байта с позиции `pos`, независимо от локали.
Ошибка Lua возникает при длине строки более 192 байт (`MaxAppString`),
неверном типе аргумента, нецелом индексе, выходе за диапазон или неверной
последовательности в этой позиции, включая старт внутри символа. Курсор
читает U+0000, но ограничения на нулевой байт в текстовых полях API сохраняются.

## Время и чтение системных значений

`ignite.read(name[, key]) -> value, error`. Значение — string/integer либо nil.

| name | Permission | Значение и контекст |
| --- | --- | --- |
| `time.read` | `time.read` | UTC epoch seconds, не clock для deadlines; UI/service |
| `time.monotonic` | `time.monotonic` | monotonic milliseconds; UI/service |
| `system.info` | `system.info` | Только UI. Без ключа или с ключом `profile` возвращает ID профиля (`flint_spark` на FlinT Spark), с ключом `build_id` — ID сборки прошивки. |
| `system.power.status` | `system.power.status` | key `voltage_mv`, `age_ms`, `measured_at_ms`, `status` при наличии backend; UI |
| `system.locale.read` | `system.locale.read` | строка locale по key; UI |
| `system.theme.read` | `system.theme.read` | строка theme по key; UI |
| `system.settings.read` | `system.settings.read` | string/integer по key; utc_offset_minutes и ble_available — integer; UI |
| `packages.list` | `packages.list` | ограниченный список для UI; для выбора используйте catalog |

Не объявляйте charging/SOC, если backend не предоставляет их. Неизвестное имя —
`not_supported`; неизвестный ключ поддержанного сервиса может быть `source_unavailable`.
Service реализует только время из этой таблицы. Его `ignite.read` не даёт Companion access.

В Core экранный компонент с разрешением `system.settings.read` может вызвать
`ignite.read('system.settings.read', 'time_source')`. Ключ доступен только для чтения.
При успехе второй результат равен `0`, а первый содержит строку.

| Значение | Источник времени |
| --- | --- |
| `unset` | Текущее время неизвестно. |
| `checkpoint` | Core восстановил приблизительное время из сохранённой отметки. |
| `rtc` | Core получил время от аппаратных часов. |
| `manual` | Время задано вручную на часах. Подтверждение RTC не меняет этот источник. |
| `companion` | Core принял запрос `time_set`. Запись в RTC может ещё ожидать подтверждения или завершиться ошибкой. |

Для чтения самого времени нужно отдельное разрешение `time.read`. Без разрешения
`system.settings.read` запрос источника возвращает `nil, 5` (`permission_denied`).
В изолированном предпросмотре при выборе циферблата даже с этим разрешением
результат будет `nil, 4` (`not_supported`). На старых версиях Core ключ может быть
недоступен. Обрабатывайте ошибку отдельно от `unset`.

`ignite.schedule(interval_ms) -> error`: 0 выключает update, 1..86400000 задаёт интервал
UI; для service действует model minimum (по умолчанию 100 ms). `ignite.timer(id,
delay_ms, repeat_boolean) -> error`: id 1..8, delay 0 отменяет timer, иначе до 86400000
и не меньше model minimum. Нужен `time.timer.create`. Timer повторно с тем же ID заменяет
предыдущий timer этого instance.

### Уведомления об изменении времени

Успешное чтение `time_source`, в том числе при загрузке, подписывает текущий экземпляр
экранного компонента на `event('time_changed', 0)`. Повторное чтение сохраняет одну
подписку. Core ставит событие в очередь, когда принимает ручную установку времени или `time_set` от Companion,
впервые получает достоверное время RTC или успешно меняет `utc_offset`, `hour_format`,
`date_format` либо `week_start`. Сохранение прежнего значения настройки, отклонённый
запрос и последующий результат записи в RTC событие не вызывают.

Изменения до доставки объединяются в один вызов. В обработчике перечитайте актуальные
значения. Core вызывает его после ввода, до таймеров и планового `update`, в рамках
общего бюджета такта. Уведомление работает даже при `ignite.schedule(0)`, сохраняет
установленные сроки и не даёт прав на действия от имени пользователя. Для обычного
хода часов по-прежнему нужно задать расписание обновлений.

При приостановке или остановке компонента Core удаляет подписку и ожидающее уведомление.
В обработчике `resume` заново прочитайте `time_source`, чтобы обновить данные и подписаться.
Фоновые службы и изолированный предпросмотр при выборе циферблата таких событий не получают.

## Профиль питания и язык

Если приложению нужны события изменения настроек, укажите в маске возможностей
`CapPreferenceEvents` (131072). Тогда устройство без поддержки события отклонит
пакет до установки. [«Об устройстве»](DEVICE-INFO.md) также требует
`CapTouchBounds` (65536).

Экранный компонент Lua с `app_api:1` может подписаться на каждый ключ отдельно,
в том числе при загрузке. Для каждого чтения объявите одноимённое автоматическое
разрешение с пустой областью действия. При отказе в доступе подписка не создаётся.

- Успешное чтение `ignite.read('system.settings.read', 'power_profile')` подписывает компонент на изменения действующего профиля питания.
- Разрешённый вызов `ignite.read('system.locale.read', 'language_code')` отслеживает код языка и его доступность. Если в локали нет ключа, вызов возвращает `nil, source_unavailable` и всё равно создаёт подписку. Core уведомляет компонент при появлении, изменении или исчезновении кода.

Если меняется значение одного из отслеживаемых ключей, Core вызывает обработчик
даже при `ignite.schedule(0)`. Все изменения до доставки дают один вызов
`event('preferences_changed', 0)`. Событие не содержит ключей и значений.
В обработчике перечитайте нужные данные. У новой локали код языка может отсутствовать.
При ошибке записи или смене локали с сохранением кода языка уведомления нет.

После ввода Core доставляет сначала ожидающее событие `time_changed`, затем
`preferences_changed`, до таймеров и планового обновления. Все вызовы делят бюджет
такта. Уведомление сохраняет сроки вызовов и не даёт прав на действия от имени
пользователя. При приостановке и остановке Core удаляет подписки и ожидающие события.
При возобновлении работы или новом запуске перечитайте ключи. Фоновые службы
и изолированный предпросмотр уведомлений не получают. Нужна сборка Core с поддержкой события.

## UI, ресурсы и навигация

| Вызов | Результат | Условия и пределы |
| --- | --- | --- |
| `ignite.value(key, value)` | нет | UI, до 16 ключей; integer i32 или UTF-8 string до 192 bytes; `${app.key}` |
| `ignite.set(node, property, integer)` | обычно нет; `image` возвращает error | UI, node index/named `ui.id`; свойства `x/y/w/h/color/visible/image/catalog`; фон первого узла защищён |
| `ignite.catalog(index)` | name, target, error | UI, `packages.list`, bounded catalog; index начинается с 0 |
| `ignite.action(key, value)` | error | UI, `ui.navigation`; переходы требуют текущего focused пользовательского ввода |
| `ignite.log(text)` | error | UI, UTF-8 до 128 bytes, первые 8 сообщений на запуск |

`image` принимает ID собственного подготовленного FLIM-ресурса, нужен `ui.resources`.
Это не загрузка PNG/URL на устройстве. [Ресурсы, имена узлов и цвет](FLIM.md),
[навигация и input contract](SDK.md). Привилегированные factory actions проверяют
фактическое factory происхождение, не строку package ID. `ignite.services` предназначен
только доверенному factory management, не сторонним приложениям.

## Хранилище

UI: `ignite.storage_get(key) -> string,error` либо `ignite.storage_get(key, default_i32) -> integer,error`, `storage_set(key,value) -> error`,
`storage_delete(key) -> error`. Нужен `storage.private`. Default только i32; записываемый value — i32 либо
UTF-8 string до 192 bytes. Key — 1..32 `[a-z0-9_]`, не путь. До 16 keys/4096-byte файла,
успешные записи не чаще одной в секунду на Core. Это синхронное приватное UI-хранилище;
не используйте его на каждый кадр. CRC не является шифрованием/подписью.
Обновление/rollback того же ID/publisher сохраняет данные; uninstall удаляет app kv.

Service не имеет этих синхронных функций. UI/service совместно используют state API:

| Вызов | Результат | Ограничения |
| --- | --- | --- |
| `ignite.ipc.send(component, topic, value)` | error | `app.ipc`; тот же package generation; component <=64, topic <=32 bytes |
| `ignite.state.read(key)` | value, revision, error | `storage.private`; key <=32, до 16 keys |
| `ignite.state.commit(expected_revision, writes)` | revision, error | атомарный RAM batch 1..8 keys, конфликт — `conflict` (16) |
| `ignite.state.flush()` | ticket, error | bounded async persistence; успех запроса не означает durable сохранение |

Значения IPC/state: boolean, int64, finite double, UTF-8 string <=96 bytes. Нет table/
function/reference между VM. `message(sender_component,topic,value)`, `state(revision)`,
`persisted(ticket,error)`, `policy(value)` доставляются с live authorization. Inbox 8 events;
messages при переполнении отклоняются, state/policy coalesce. Global flush не чаще
model `minFlushMs` (60000 ms по умолчанию); installation имеет приоритет. Отмена instance
удаляет pending flush/results; shared RAM state принадлежит пакету, а не одной VM.
[Persistence и восстановление](BACKGROUND-SERVICES.md).

## Датчики и outputs

| Вызов | Результат | Условия |
| --- | --- | --- |
| `ignite.sensors.catalog(index)` | metadata, error | index 1..16; не запускает сбор |
| `ignite.sensors.read(source, mask, last_known_boolean)` | snapshot, error | все 3 аргумента обязательны, cache only |
| `ignite.sensors.refresh(source, mask, timeout_ms)` | handle, error | async, timeout 1..60000 |
| `ignite.sensors.subscribe(source, mask, interval_ms)` | handle, error | async, source/model bounds |
| `ignite.sensors.unsubscribe(handle)` | error | только собственный handle; отменяет refresh или subscription |
| `ignite.beep(hz, duration_ms)` | error | `audio.play`; service также `audio.background`; нужен buzzer backend |
| `ignite.brightness(percent, duration_ms)` | error | только UI, live session grant `ui.brightness`, временный override |

Sensor callback: `sensor(handle,snapshot,error,drops,refresh_finished)`. Source 0 выбирает
основной источник детерминированно. Mask, SI units, source/sample identity, error/status,
timestamp/age, expiry и motion axes определены в [Sensor reference](SENSORS.md).
До 8 subscriptions и 8 refresh/instance, общий hard максимум 40 каждого. Нельзя
отменять чужой handle. Отзыв прекращает будущую доставку и demand, но уже переданные
приложению значения невозможно удалить из его памяти задним числом.

Beep не является playback/haptics: OS ограничивает 100..10000 Hz, непрерывный burst
5 seconds даже с retunes, интервалы команд и duty cycle. Brightness 5..100%,
1..5000 ms; после override восстанавливается системная политика. Ограничения backend
могут быть строже. Нет оборудования — `not_supported`, не виртуальный результат.

## Рабочие примеры

Полные manifest и Lua, собираемые общим compiler: [counter](../../examples/counter/project.json),
[sensors](../../examples/sensors/project.json), [UI + service](../../examples/thermometer-service/project.json).
Не переносите один Lua-фрагмент без component capabilities/permissions. Quickstart
показывает build/check/run, trusted scenario grants и установку через Flare.
