# Horizon в Zoof Launcher

[Horizon](https://github.com/zoof-cmd/horizon) — Minecraft: Java Edition 26.3, переписанный на Rust. В Zoof Launcher
он встроен напрямую, без `horizon-launcher`: лаунчер сам скачивает сборку игры, готовит её ресурсы из файлов
Minecraft 26.3 и запускает `horizon-client` по контракту Horizon `docs/api/launch-guide.md`.

## Инстанс Horizon

Это обычный инстанс Minecraft 26.3, в котором есть локальный компонент **Horizon** (`patches/rs.horizon.json`,
uid `rs.horizon`, требует `net.minecraft` = 26.3, трейт `horizon`). Компонент виден на странице «Версия», как
загрузчик модов. Инстанс считается Horizon-инстансом, пока этот компонент включён (`Horizon::isHorizon`).

Создание: «Новый инстанс» → «Свой» → Minecraft 26.3 → загрузчик **Horizon**. Версии Horizon выбирать не нужно:
инстанс всегда играет самую свежую сборку.

Старые инстансы с `InstanceType=Horizon` переводятся автоматически при загрузке
(`InstanceList::migrateHorizonInstance`): папка `horizon/` становится `minecraft/`, добавляются Minecraft 26.3 и
компонент Horizon. Папка `horizon-backend/` больше не используется, её можно удалить вручную.

## Запуск

Сначала обычные шаги Prism: метаданные, Java, библиотеки и ассеты Minecraft 26.3, аккаунт. Затем:

1. **HorizonBuildTask** — берёт `releases/latest` репозитория из настройки `HorizonBuildsRepo`
   (по умолчанию `zoof-cmd/horizon`), скачивает архив своей платформы (`horizon-linux-x86_64.tar.gz` или
   `horizon-windows-x64.zip`), сверяет SHA-256 с `SHA256SUMS`, распаковывает в `<data>/horizon/builds/<tag>`
   (метка готовности — `.installed`). Без сети или при ошибке играет самая свежая уже установленная сборка.
2. **HorizonPrepareStep** — `horizon-prepare --check --output <data>/horizon/resources/<tag>`; если ресурсы не
   готовы, один раз скачивает серверный jar Mojang (`<data>/horizon/server/26.3/server.jar`, пины из
   `research-lock.json` сборки) и запускает `horizon-prepare --prepare --prism-dir <инстанс> --complete
   --progress json` с Java инстанса. Ресурсы общие для всех инстансов одной сборки.
3. **HorizonGameStep** — `horizon-client --resources … --game-dir <minecraft/> --home <minecraft/>`, размер окна или
   `--fullscreen` из настроек инстанса, быстрый вход в мир/на сервер. Сессия:
   - Microsoft — JSON сессии через stdin (`--session-stdin`), токен не попадает в командную строку;
   - Ely.by — то же плюс локальный документ discovery (`HORIZON_API_DISCOVERY`), указывающий на Ely.by;
   - офлайн — имя через `HORIZON_PLAYER_NAME`: одиночная игра, LAN и серверы без проверки аккаунта.

Ely.by-патч Java (authlib-injector) для Horizon не применяется.

## Моды

Страницы инстанса: «Моды» (`minecraft/horizon-mods/`) и «Нативные моды» (`minecraft/horizon-native-mods/`) —
стандартные страницы Prism над `HorizonModFolderModel`. Мод — файл `.hmod` (zip с `horizon-mod.toml`); имя,
версия, авторы, описание и иконка берутся из манифеста.

Horizon не понимает `.disabled`: включённость хранится в `minecraft/horizon-mods.txt` (строки `mod.<id>:true|false`),
и новый мод игра по умолчанию выключает. Поэтому лаунчер переключает моды только через этот файл, а мод,
установленный через лаунчер (кнопка, перетаскивание, скачивание), сразу включает. Нативный мод, добавленный на
страницу обычных модов, всё равно кладётся в `horizon-native-mods/`.

Нативные моды — код на Rust, который собирается и запускается без песочницы. Перед установкой первого такого мода
лаунчер один раз спрашивает разрешение (настройка `HorizonNativeModsAllowed`).

Ресурспаки (`resourcepacks/`), шейдеры (`shaderpacks/`), миры, `servers.dat` и `options.txt` — те же, что у
Java 26.3, и показываются обычными страницами.

## Каталог модов

Индекс `HorizonModIndexUrl` (по умолчанию `https://horizon-mirror.nikitagrimm.de/mods/index.json`) — источник
**Horizon** в стандартных окнах загрузки (`HorizonMirrorAPI`, провайдер `ResourceProvider::HORIZON`, загрузчик
`ModLoaderType::Horizon`). У Horizon-инстанса окно «Скачать моды» показывает только его (моды Modrinth и CurseForge
для Java к Horizon не подходят); в окнах ресурспаков и шейдеров он идёт первым рядом с Modrinth и CurseForge.
Файл сверяется с SHA-256 из индекса.

## Настройки

«Настройки → API → Horizon»: репозиторий сборок (`HorizonBuildsRepo`), URL индекса модов (`HorizonModIndexUrl`),
зеркало SDK для нативных модов (`HorizonSdkMirror`). Пустое поле — значение по умолчанию.

## Сборки Horizon

Сборки публикует CI форка [zoof-cmd/horizon](https://github.com/zoof-cmd/horizon)
(`.github/workflows/zoof-release.yml`, только GitHub-hosted раннеры): wasm-std, exporters (Minecraft 26.3 качается
с Mojang по пинам `research-lock.json` и в релиз не попадает), сборка Linux x86_64 и Windows x64 через
`cargo xtask package`, архив исходников. Релиз — `nightly-<дата>-<sha7>` с `SHA256SUMS`, помечается latest.

## Раскладка данных

```
<data>/horizon/builds/<tag>/          сборка игры (+ .installed)
<data>/horizon/resources/<tag>/       подготовленные ресурсы
<data>/horizon/server/26.3/server.jar серверный jar Mojang для подготовки
instances/<имя>/minecraft/            папка игры: saves, options.txt, horizon-mods*, logs, …
```

## Тесты

`HorizonModFiles`, `HorizonModManifest`, `HorizonModIndex*`, `HorizonModFolderModel`, `HorizonGameLaunch`
(JSON сессии), `HorizonElyDiscovery`.
