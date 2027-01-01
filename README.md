<p align="center">
  <img src=".github/assets/readme-hero.svg" alt="Flint IgniteSDK: исходники JSON и Lua превращаются в пакет .ignit и запускаются в Runtime" width="960">
</p>

# Flint IgniteSDK

**SDK для приложений, циферблатов и фоновых служб FlinT.** Соберите пакет `.ignit` из проекта и Lua-кода, проверьте его и запустите сценарий без подключения часов.

[![Сборка и тесты IgniteSDK на main](https://github.com/DeeTech-Labs/Flint-IgniteSDK/actions/workflows/sdk.yml/badge.svg?branch=main)](https://github.com/DeeTech-Labs/Flint-IgniteSDK/actions/workflows/sdk.yml) [![Руководства IgniteSDK на русском и английском](.github/assets/badge-docs.svg)](docs/ru/README.md) [![Проект примера Persistent Counter](.github/assets/badge-counter.svg)](examples/counter/) [![Условия смешанной лицензии IgniteSDK](.github/assets/badge-license.svg)](LICENSE)

> **Первый запуск:** [соберите и запустите счётчик →](#быстрый-старт)

[Документация](#документация) · [Лицензия](#лицензия) · [Участники](#участники)

[English version](docs/en/README.md) · [Сайт экосистемы](https://flint.deetech.ru/) · [DeeTech Labs](https://github.com/DeeTech-Labs)

## Быстрый старт

Начните с [Persistent Counter](examples/counter/): он обрабатывает нажатия, сохраняет счёт и восстанавливает его после перезапуска. Вы соберёте `.ignit`, проверите его валидатором и прогоните [готовый сценарий](examples/counter/scenario.json).

Нужны **Git, CMake 3.21+, компилятор C/C++ с поддержкой C++20 и Python 3.11+**. На Linux и macOS выполните команды из корня клона SDK; они рассчитаны на CMake с одноконфигурационным генератором. Для Visual Studio, Ninja и MinGW под Windows см. [первое приложение](docs/ru/APP-QUICKSTART.md).

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
python3 -m venv build/readme-venv
PY="$PWD/build/readme-venv/bin/python"
"$PY" -m pip install Pillow

cmake -S . -B build/readme -DCMAKE_BUILD_TYPE=Release \
  -DPython3_EXECUTABLE="$PY" -DFLINT_PLATFORM_TESTS=OFF
cmake --build build/readme --parallel 2

"$PY" tools/ignite.py build examples/counter/project.json build/readme/counter.ignit \
  --validator build/readme/ignite-check
"$PY" tools/ignite.py run build/readme/counter.ignit \
  --scenario examples/counter/scenario.json --runner build/readme/ignite-run \
  --image build/readme/counter.ppm
```

Успех: валидатор сообщает `"runtime_compatible": true`, сценарий завершается без ошибок, а в `build/readme/` появляются пакет `counter.ignit` и снимок экрана `counter.ppm`. Сценарий проверяет, что после перезапуска счёт равен `Count: 2`. Сборка генерирует реестры, системные пакеты и примеры в каталоге сборки, не переписывая исходники.

## Что внутри

| Задача | Куда смотреть |
| --- | --- |
| Сделать Ignite | [Первое приложение](docs/ru/APP-QUICKSTART.md), [формат проекта и инструменты SDK](docs/ru/SDK.md) |
| Написать логику | [Lua API](docs/ru/LUA-API.md), [полный исходник счётчика](examples/counter/main.lua) |
| Добавить данные с датчика или фоновый сбор | [Датчики](docs/ru/SENSORS.md), [фоновые службы](docs/ru/BACKGROUND-SERVICES.md) |
| Подключить SDK к приложению или прошивке | [Архитектура, Core и бинарные форматы](docs/ru/ARCHITECTURE.md), [подключение SDK](docs/ru/SDK.md) |
| Сверить заводские пакеты OS и Flare | [Генерация и побайтное сравнение](docs/ru/SDK.md#factory) |

## Исполнение приложений

Здесь живут общие для FlinT OS, Flare Preview и локального симулятора **Core, переносимый Runtime, контракты и инструменты SDK**. OS и Flare подключают закреплённые коммиты как Git-подмодуль `platform/`.

Номинальные версии OS API, Face SDK, формата пакетов и Companion — **1**. Ревизия контракта и идентификатор сборки проверяются отдельно: совпадения версии 1 недостаточно для бинарной совместимости.

Lua 5.4.9 уже входит в SDK и выполняется с ограничениями. Фоновые службы используют отдельные VM, явные разрешения и общий бюджет; фактический допуск определяется моделью. Прогон на компьютере не проверяет память устройства, датчики, USB/BLE или автономность.

## Документация

[Индекс по аудиториям](docs/ru/README.md) · [Пример PC Monitor](docs/ru/PC-MONITOR.md) · [Установка и подключение SDK](docs/ru/SDK.md) · [Вклад в SDK](CONTRIBUTING.md)

## Лицензия

Лицензирование смешанное: Core/Runtime и собственный код по умолчанию используют **PolyForm Noncommercial 1.0.0**. Собственные публичные заголовки, спецификации, примеры и инструменты имеют исключение **Apache-2.0**; точные границы описаны в [LICENSE](LICENSE). Сторонние компоненты сохраняют свои лицензии. Бинарники с Runtime не становятся Apache-2.0 из-за лицензии исходника оболочки.

[Разрешение разработчикам](docs/ru/SDK-DEVELOPMENT-PERMISSION.md) описывает разработку бесплатных и платных независимых Ignite, [разрешение сообществу](docs/ru/COMMUNITY-EXCEPTION.md) — любительские устройства по себестоимости. См. [все условия](docs/ru/LICENSING.md) и [уведомления о компонентах](NOTICE).

## Участники

Поддерживают Flint IgniteSDK разработчики, тестировщики и авторы документации. [Список участников на GitHub](https://github.com/DeeTech-Labs/Flint-IgniteSDK/graphs/contributors) · [Как помочь проекту](CONTRIBUTING.md)
