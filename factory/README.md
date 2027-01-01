# Заводские пакеты / Factory packages

Исходники заводской поставки находятся в [system](../system). Каждый проект
`system/*.json` задаёт одноимённый пакет `.ignit`. CMake запускает
[генератор](../tools/build_system.py) в каталоге конкретной сборки.
Исторические копии пакетов удалены. Если симулятор использовал путь `factory/`,
сгенерируйте пакеты из корня SDK и укажите `build/generated/factory`.
Нужны Python 3.11+ и Pillow.

The factory sources live in [system](../system). Each `system/*.json` project
produces one `.ignit` file with the same stem. CMake runs the
[generator](../tools/build_system.py) for each build. Historical copies have
been removed. If your simulator used `factory/`, generate the packages from
the SDK root and point it to `build/generated/factory`. Use Python 3.11+ and Pillow.

```sh
python3 -B tools/build_system.py --output build/generated/factory --skip-examples
```

Для сверки готовых сборок OS и Flare см. [инструкцию](../docs/ru/SDK.md#factory).
To compare completed OS and Flare builds, see the [guide](../docs/en/SDK.md#factory).
