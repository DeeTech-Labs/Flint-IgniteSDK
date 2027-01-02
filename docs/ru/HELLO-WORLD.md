# Hello World

[Оглавление](README.md) · [English](../en/HELLO-WORLD.md) · [Исходник](../../examples/hello-world/project.json)

После сборки SDK пакет находится в `<build>/generated/examples/hello-world/sample.ignit`. При установке он копируется в `<prefix>/share/FlintIgniteSDK/examples/hello-world/sample.ignit`.

Создайте папку, доступную для записи, например `hello-world` в «Документах». Скопируйте в неё файл `<prefix>/share/FlintIgniteSDK/examples/hello-world/project.json`. Откройте терминал **в своей папке** и выполните команды ниже. В Linux и macOS добавьте `<prefix>/bin` в PATH. В PowerShell вместо `ignite` пишите `python "C:\путь к SDK\bin\ignite"`, указав свой путь установки.

```sh
mkdir build
ignite build project.json build/hello.ignit
ignite run build/hello.ignit --image build/hello.ppm
```

![Hello World на экране Spark 280×240](../en/hello-world.png)

Единственный компонент рисует фон и центрирует приветствие по x = 140 с базовой линией y = 130. Достаточно разрешения `ui.render`. Пример работает без Lua.

Измените поле `text` в своей копии `project.json`, сохраните файл и повторите две команды `ignite`. Откройте `build/hello.ppm`, чтобы увидеть новое приветствие. Файлы установленного SDK останутся без изменений.
