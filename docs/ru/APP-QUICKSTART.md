# Первое Ignite-приложение

[Индекс](README.md) · [English](../en/APP-QUICKSTART.md) · [Lua API](LUA-API.md)

## 1. Подготовьте окружение

Нужны Git, CMake 3.21+, C/C++20 toolchain, Python 3.11+ и Pillow. Lua 5.4.9 уже
включена; системный Lua не нужен. На Windows откройте Developer PowerShell для
Visual Studio либо окружение выбранного MinGW kit. Не смешивайте компиляторы в
одном build. Ниже PowerShell, команды выполняются из корня **IgniteSDK**:

```powershell
python -m venv build/docs-venv
build/docs-venv/Scripts/python -m pip install Pillow
cmake -S . -B build/docs-sdk -DPython3_EXECUTABLE="$PWD/build/docs-venv/Scripts/python.exe"
cmake --build build/docs-sdk --config Debug --parallel 2
ctest --test-dir build/docs-sdk -C Debug --output-on-failure
```

Ожидается `100% tests passed`. Для Linux/macOS используйте `python3`, interpreter
`build/docs-venv/bin/python` и добавьте `-DCMAKE_BUILD_TYPE=Debug`; executables лежат
в `build/docs-sdk/`, а не в `Debug/`. Это переносимые команды, не утверждение о
запуске всех ОС. Pillow требуется и при configure для генерации factory assets.

На Windows Ninja/MinGW замените пути `build/docs-sdk/Debug/ignite-check.exe` и `ignite-run.exe` на `build/docs-sdk/ignite-check.exe` и `build/docs-sdk/ignite-run.exe`: подкаталог Debug относится к Visual Studio.

Для временных CLI-файлов создайте temp/; в PowerShell задайте `$env:TEMP="$PWD/temp"` и `$env:TMP=$env:TEMP`, на Linux/macOS — `mkdir -p temp` и `export TMPDIR="$PWD/temp"`.

## 2. Создайте и проверьте пакет

`init` создаёт декларативный watchface без Lua. Каталог назначения должен отсутствовать.
Для запуска именно Lua начните с сопровождаемого примера `examples/counter`.

```powershell
build/docs-venv/Scripts/python tools/ignite.py init build/my-clock --id demo.clock --publisher demo
build/docs-venv/Scripts/python tools/ignite.py build build/my-clock/project.json build/my-clock.ignit --validator build/docs-sdk/Debug/ignite-check.exe
build/docs-venv/Scripts/python tools/ignite.py check build/my-clock.ignit --validator build/docs-sdk/Debug/ignite-check.exe
build/docs-venv/Scripts/python tools/ignite.py run build/my-clock.ignit --time 12:34 --locale ru --image build/my-clock.ppm --runner build/docs-sdk/Debug/ignite-run.exe
build/docs-venv/Scripts/python tools/ignite.py build examples/counter/project.json build/counter.ignit --validator build/docs-sdk/Debug/ignite-check.exe
build/docs-venv/Scripts/python tools/ignite.py run build/counter.ignit --scenario examples/counter/scenario.json --runner build/docs-sdk/Debug/ignite-run.exe --image build/counter.ppm
```

Проверьте `runtime_compatible:true` в отчёте и откройте `build/my-clock.ppm`.
На экране 280×240 появятся «Часы», время 12:34 и дата 01.01.2025.
Повторный запуск с теми же параметрами даёт тот же `pixel_hash`.
Ввод проверяет отдельный сценарий счётчика. Подробнее о [параметрах предпросмотра](SDK.md).
Команда `ignite init` задаёт компоненту `"type": "watchface"` и `"role": "clock"`.
Эта роль позволяет назначить циферблат основным. Если у вашего проекта роль не задана,
добавьте её к компоненту циферблата и пересоберите пакет.

Для интерактивного просмотра во Flint Flare откройте **Подключение → Запустить симулятор**.
Откройте **Ignite Hub → Установленные приложения**, нажмите **Установить Ignite**
и выберите собранный файл `.ignit`. В карточке пакета нажмите **Сделать часами**. Откройте **Обзор → Экран часов**. Для сборки прямо во Flare
выберите **Ignite Hub → Установленные приложения → Ignite Studio**.
Проверка на компьютере не измеряет доступную память платы, работу USB/BLE или подлинность издателя.

### Расширение FlinT Ignite Tools для VS Code

После сборки из раздела 1 выполните из корня SDK следующие команды. Для Linux
и macOS замените `python` на `python3`. VSIX собирается стандартной библиотекой
Python и включает схему из этой ревизии SDK. Команды ниже используют отдельный
профиль и каталог расширений. Для повторного запуска достаточно последней команды.

```powershell
cmake --install build/docs-sdk --config Debug --prefix build/sdk
python editors/vscode/package.py
code --user-data-dir temp/vscode-profile --extensions-dir temp/vscode-extensions --install-extension build/vscode/flint-ignite.vsix --force
code --user-data-dir temp/vscode-profile --extensions-dir temp/vscode-extensions examples/counter
```

Для проверки VSIX после сборки установите Node.js 22 и выполните из корня SDK
`python editors/vscode/verify.py` интерпретатором с Pillow. Параметр `--host`
дополнительно запускает VS Code с временным профилем и копией примера в `build/`.
Он требует графического сеанса и команды `code` в PATH.

В пользовательских настройках VS Code укажите в `flintIgnite.cliPath` абсолютный
путь к `build/sdk/bin/ignite` (на Windows тоже без расширения), в
`flintIgnite.pythonPath` — путь к интерпретатору с Pillow из раздела 1.
По умолчанию используется `python3`, в Windows — `python.exe`. Оставьте рядом с
`ignite` установленные валидатор, симулятор и папку `ignite-preview`. Пути к
программам задаются на уровне пользователя. В режиме ограниченного доступа
доступны подсказки Lua. Для подключения схемы и запуска CLI нужно доверие к рабочей области.

Откройте Ignite-файл `project.json` и выполните **Ignite: Enable Schema for Current Project**.
Команда добавит в `json.schemas` настроек папки привязку только для этого пути.
Ссылка ведёт на локальную копию схемы в расширении. После обновления, переноса
расширения или открытия общей рабочей области на другом компьютере повторите
команду для каждого нужного проекта. Она заменит устаревшие привязки Ignite
для открытого файла и сохранит остальные схемы. Чтобы отключить проверку,
удалите запись Ignite из `json.schemas`.

При выборе проекта расширение ищет строковые `id`, `publisher`
и массив `components`. Манифесты с `$schema` пропускаются.

В файле Lua
наберите `ignite.` или `ignite.sensors.` для подсказок с сигнатурами.
Подсветка и список функций отражают [API SDK](LUA-API.md). Доступ зависит от
типа компонента, включённых API и разрешений.

В доверенной локальной рабочей области сохраните файлы и откройте палитру команд.

- **Ignite: Diagnose SDK** запускает `ignite doctor` и выводит результаты в канал Ignite.
- **Ignite: Initialize Project** создаёт декларативный циферблат. Введите имя новой папки, ID проекта и издателя.
- **Ignite: Build Project** ищет ближайший к активному файлу манифест Ignite в пределах рабочей области и собирает проект в `build/ignite.ignit` рядом с исходным `project.json`. Перезапись разрешена для обычного файла с одной ссылкой, если `ignite check` подтвердил тот же ID проекта и издателя. При конфликте выберите другое место для существующего файла.
- **Ignite: Check Package** проверяет этот пакет с диска. Результат доступен в канале вывода Ignite. После правки исходников сначала выполните сборку.
- **Ignite: Preview Project** пересобирает проект и показывает первый кадр `ignite run` без нажатий. Работает и с циферблатом из `init`.
- **Ignite: Preview Scenario** пересобирает проект, запускает открытый JSON-сценарий через `ignite run --scenario` и показывает последний кадр. Если открыт `project.json` или Lua, команда использует соседний с проектом `scenario.json` либо предлагает выбрать файл. Попробуйте `examples/counter/scenario.json`. При ошибке шага откройте его через Problems.

Оба режима предпросмотра собирают пакет в отдельном временном каталоге внутри `build/` и удаляют его после запуска. Сохранённый пакет обновляет только **Build Project**.

При нескольких компонентах `app` или `watchface` выберите экран из списка.
Настройки `flintIgnite.previewTime` (например, `12:34`) и `flintIgnite.previewLocale`
(`ru` или `en`) применяются к обоим режимам. Пустые значения используют настройки CLI.
Каждый запуск сценария получает временное хранилище. Канал Ignite содержит
отчёт симулятора с `pixel_hash`.

Ошибки в панели Problems ведут к позиции в JSON или к началу файла, если CLI
не сообщил позицию. При использовании расширения пропустите ручную настройку схемы ниже.

## 3. Поймите project.json

Для подсказок и проверки полей в VS Code добавьте в настройки рабочей области
следующее сопоставление. Здесь корень рабочей области совпадает с корнем SDK.
Для отдельного проекта укажите абсолютный URI файла [схемы](../../spec/project.schema.json).

```json
{
    "json.schemas": [
        { "fileMatch": ["${workspaceFolder}/examples/counter/project.json"], "url": "./spec/project.schema.json" }
    ]
}
```

Компилятор отклоняет поле `$schema` в самом `project.json`. Запустите `ignite build`
и `ignite check` для проверки ссылок, уникальности идентификаторов, битов возможностей
и лимитов в байтах. Для тестов схемы нужен пакет Python `jsonschema` версии 4
с поддержкой Draft 2020-12. Из корня SDK выполните `python3 tests/test_project_schema.py`.

Начинайте массив `ui` с прямоугольника на весь экран, например
`{"kind":"rect","w":280,"h":240}`. Координаты `x` и `y` можно опустить
или задать равными нулю. Схема проверяет поля корня по правилам для `rect`.

[counter/project.json](../../examples/counter/project.json) — полный исполняемый
образец. Корень содержит `id/name/publisher/version/components`, а каждый component —
собственные `type`, `budget`, `capabilities`, `permissions`, `logic` и UI при наличии.
`app_api:1`, `sensor_api:1`, `ipc_api:1` также задаются в component. Старые root-поля
отклоняются. `logic.path` и до восьми `logic.includes` читаются compiler относительно
корня проекта; итоговый Lua-текст ограничен 16 КиБ. На устройстве нет `require`.

`permissions` запрашивает доступ; grant выдаёт доверенный Core по явному действию
пользователя. Publisher — metadata, не криптографическое доказательство личности.
48..144 КиБ Lua budget включает native/loader allowances: это не размер доступного
Lua heap. Не повышайте бюджет автоматически при OOM.

## 4. Добавьте датчик и службу

Сначала соберите и проверьте [sensors](../../examples/sensors/project.json) теми же
командами `build` и `check`. Для чтения температуры компоненту нужны `sensor_api:1`,
`app_api:1`, возможность Lua 64 и объявление `sensors.temperature`. После установки
откройте **Ignite Hub → Разрешения**, выберите пакет, нажмите **Разрешить** в строке
**Температура** и подтвердите постоянный доступ.

При выборе источника 0 ядро подбирает источник для запрошенных каналов по фиксированным
правилам. Вызовы читают кэш или ставят запрос в очередь. Lua не ждёт обмена по I2C
или преобразования сигнала. `nil` и ошибка означают отсутствие измерения. [Единицы, callbacks и freshness](SENSORS.md).

Для пары UI + background используйте полный
[thermometer-service](../../examples/thermometer-service/project.json). Он содержит
`main` и `worker`, отдельные VM и общий статически включённый `shared.lua`.

```powershell
build/docs-venv/Scripts/python tools/ignite.py build examples/thermometer-service/project.json build/thermometer.ignit --validator build/docs-sdk/Debug/ignite-check.exe
build/docs-venv/Scripts/python tools/ignite.py run build/thermometer.ignit --scenario examples/thermometer-service/scenario.json --runner build/docs-sdk/Debug/ignite-run.exe --factory build/docs-sdk/generated/factory --image build/thermometer.ppm
```

Шаги `permission` выполняет доверенный тестовый сценарий. На часах доступ подтверждает
пользователь. Сценарий проверяет запуск службы, работу без открытого экрана приложения,
отзыв доступа к датчику и остановку.

Для ручной проверки во Flare выполните следующие шаги.

1. Выберите **Подключение → Запустить симулятор**. В **Ignite Hub → Установленные приложения**
   нажмите **Установить Ignite** и выберите `build/thermometer.ignit`.
2. В карточке пакета откройте **Разрешения**. В строках **Температура** и **Влажность**
   нажмите **Разрешить** и подтвердите каждый запрос.
3. Вернитесь на вкладку **Установленные приложения** и нажмите **Управление службой worker**.
   В разделе **Диагностика → Фоновые службы** нажмите **Разрешить выполнение…**,
   подтвердите доступ, нажмите **Запустить** и дождитесь состояния **Работает**.
4. В Ignite Hub нажмите **Открыть main**. На экране приложения появятся последние
   показания. После закрытия экрана служба продолжает сбор.

Во Flare кнопка **Остановить** останавливает службу, а **Запретить выполнение** также
отзывает разрешение на запуск. На часах откройте **Приложения → Службы** и выберите
службу. Там доступны **Стоп** и **Отозвать**.

Автозапуск по умолчанию выключен. Во Flare нажмите **Разрешить автозапуск…**,
подтвердите разрешение и включите **Запускать службу автоматически**. Пример хранит
шесть пар показаний в оперативной памяти и записывает их в хранилище не чаще раза
в минуту. [Полный контракт](BACKGROUND-SERVICES.md).

## 5. Установите на устройство

Подключите часы к Flare и дождитесь проверки совместимости. В **Ignite Hub → Установленные
приложения** нажмите **Установить Ignite** и выберите собранный файл `.ignit`.
Дождитесь подтверждения и выдайте только нужные права. Запустите приложение и службу отдельно. В базовом профиле FlinT Spark термометр
показывает `not supported`. Ему нужен один источник температуры и влажности,
например внешний BME280, настроенный в прошивке. [Пошаговые пользовательские действия](https://github.com/DeeTech-Labs/Flint-Flare/blob/main/docs/ru/USER-GUIDE.md).

Если validator сообщает `incompatible_contract`, пересоберите пакет SDK той же
ревизии, что firmware/factory. При `permission_denied` проверьте declaration нужного
component и подтверждённый grant; при `resource_exhausted` — бюджет и admission.
Не стирайте пользовательские данные для обхода этих ошибок.

Используйте исходники и compiler одной согласованной ревизии SDK. Для примера UI+service пересобирайте пакет из текущего project.json: старый бинарный snapshot не заменяет исправленные исходники.
