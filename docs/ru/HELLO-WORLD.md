# Hello World

[Оглавление](README.md) · [English](../en/HELLO-WORLD.md) · [Исходник](../../examples/hello-world/project.json)

После сборки SDK пакет находится в `<build>/generated/examples/hello-world/sample.ignit`. При установке он копируется в `<prefix>/share/FlintIgniteSDK/examples/hello-world/sample.ignit`.

Из каталога данных SDK соберите приложение и получите первый кадр через установленный CLI.

```sh
ignite build examples/hello-world/project.json hello.ignit
ignite run hello.ignit --image hello.ppm
```

![Hello World на экране Spark 280×240](../en/hello-world.png)

Единственный компонент рисует фон и центрирует приветствие по x = 140 с базовой линией y = 130. Достаточно разрешения `ui.render`. Пример работает без Lua. Измените значение `text` и повторите обе команды, чтобы увидеть своё приветствие.
