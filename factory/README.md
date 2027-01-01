# Factory package snapshots

The tracked `.ignit` files here are historical snapshots. Their contract and contents may
differ from the current SDK. Build fresh packages from [system](../system) for the simulator,
FlinT OS and Flint Flare.

From the repository root, run the following command with Python and Pillow installed.

```sh
python3 tools/build_system.py --output build/generated/factory
```

Use `build/generated/factory` as the factory directory. The generator owns its output and
removes obsolete packages there. Keep user files outside that directory.

## Заводские пакеты

В этом каталоге хранятся исторические сборки. У них могут отличаться содержимое и версия
контракта. Для симулятора, FlinT OS и Flint Flare собирайте пакеты из [system](../system)
командой выше. Потребуются Python и Pillow.

Укажите каталог `build/generated/factory` как источник заводских пакетов. Генератор удаляет
из выходной папки устаревшие пакеты, поэтому храните свои файлы отдельно.
