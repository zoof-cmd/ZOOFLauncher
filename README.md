# Zoof Launcher

Лаунчер Minecraft на основе [Prism Launcher](https://prismlauncher.org) и форка
[PineconeMC / ElyPrismLauncher](https://github.com/ElyPrismLauncher/Launcher). Он умеет всё то же, что и они,
и дополнительно запускает Horizon — клиент Minecraft 26.4.1 на Rust с поддержкой старых инстансов 26.3.

Этот проект **не** связан с Prism Launcher, PineconeMC, Ely.by или Horizon и не одобрен ими.

## Возможности

- Обычные инстансы Minecraft: Java Edition, Fabric, Forge, NeoForge, Quilt, моды с Modrinth и CurseForge.
- Аккаунты Microsoft, Ely.by (вход через OAuth2 на сайте Ely.by, скины на любых серверах) и офлайн.
- **Horizon** как загрузчик Minecraft («Новый инстанс» → «Свой» → 26.4.1 → Horizon):
  - обычный инстанс без отдельного лаунчера: сборка игры скачивается и готовится сама при запуске;
  - запуск с аккаунтом, выбранным в лаунчере (Microsoft, Ely.by или офлайн);
  - моды, ресурспаки и шейдеры из каталога
    [`horizon-mirror`](https://horizon-mirror.nikitagrimm.de/mods/index.json) в стандартном окне загрузки;
  - сборки из [подписанного списка Horizon](https://dl.playhorizon.dev/dist/releases.json).

Подробности — в [docs/HORIZON.md](docs/HORIZON.md).

## Скачать

Сборки для Windows x64 и Linux собираются в
[GitHub Actions](https://github.com/zoof-cmd/ZoofLauncher/actions): откройте последний успешный запуск
workflow **Build** и скачайте артефакт для своей системы. Готовые релизы появятся на странице
[Releases](https://github.com/zoof-cmd/ZoofLauncher/releases).

Это сборки для разработки, в них могут быть ошибки.

## Переход с ElyPrismLauncher / PineconeMC

Если папки данных Zoof Launcher ещё нет, а папка `ElyPrismLauncher` есть, лаунчер продолжит работать со старой
папкой: инстансы, аккаунты и настройки сохранятся. Переменная окружения `ELYPRISMLAUNCHER_DATA_DIR` по-прежнему
учитывается; новая называется `ZOOFLAUNCHER_DATA_DIR`.

## Сборка

Общая инструкция — [build instructions](https://prismlauncher.org/wiki/development/build-instructions) Prism
Launcher. Через Nix:

```sh
nix develop
cmake -B build -G Ninja
cmake --build build
ctest --test-dir build
```

## Ключи API

[CMakeLists.txt](CMakeLists.txt) содержит публичные ключи API, унаследованные от Prism Launcher и PineconeMC
(Microsoft, CurseForge, Ely.by). Собирая лаунчер с ними, вы принимаете
[условия Microsoft Identity Platform](https://docs.microsoft.com/en-us/legal/microsoft-identity-platform/terms-of-use)
и [условия CurseForge 3rd Party API](https://support.curseforge.com/en/support/solutions/articles/9000207405-curse-forge-3rd-party-api-terms-and-conditions).
Чтобы отключить связанные функции, задайте ключам пустую строку (`""`).

## Лицензия

Код лаунчера распространяется по лицензии GPL-3.0-only (см. [LICENSE](LICENSE) и [COPYING.md](COPYING.md)).
Логотипы и связанные материалы — CC BY-SA 4.0.

Авторы: участники Zoof Launcher, PineconeMC, Prism Launcher, PolyMC и MultiMC.
