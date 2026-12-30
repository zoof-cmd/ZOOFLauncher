# Horizon в Zoof Launcher

[Horizon](https://github.com/horizon-rust/horizon) — Minecraft: Java Edition 26.4.1 и 26.3, переписанный на Rust. В Zoof Launcher
он встроен напрямую, без `horizon-launcher`: лаунчер сам скачивает сборку игры, готовит её ресурсы из файлов
Minecraft выбранной версии и запускает `horizon-client` по контракту Horizon `docs/api/launch-guide.md`.

## Инстанс Horizon

Это обычный инстанс Minecraft 26.4.1 или 26.3, в котором есть локальный компонент **Horizon** (`patches/rs.horizon.json`,
uid `rs.horizon`, требует `net.minecraft` версии инстанса, трейт `horizon`). Компонент виден на странице «Версия», как
загрузчик модов. Инстанс считается Horizon-инстансом, пока этот компонент включён (`Horizon::isHorizon`).

Создание: «Новый инстанс» → «Свой» → Minecraft 26.4.1 → загрузчик **Horizon**. В списке версий загрузчика первой
идёт «Automatic» (по умолчанию): инстанс играет самую свежую сборку своего канала (`HorizonChannel`). Ниже —
подходящие сборки из подписанного списка (`HorizonVersionList`): выбранный закрепляется за инстансом и сам не обновляется.
Версия компонента — тег закреплённой сборки или `latest` (`Horizon::autoBuild`); поменять её можно на странице
«Версия» → «Изменить версию» (`Horizon::setBuild`).

Старые инстансы с `InstanceType=Horizon` переводятся автоматически при загрузке
(`InstanceList::migrateHorizonInstance`): папка `horizon/` становится `minecraft/`, добавляются Minecraft 26.3 и
компонент Horizon. Папка `horizon-backend/` больше не используется, её можно удалить вручную.

## Запуск

Сначала обычные шаги Prism: метаданные, библиотеки и ассеты Minecraft выбранной версии, аккаунт. Java для Horizon — дело лаунчера:
вместо Java-шагов Prism работает `AutoInstallJava` в режиме Horizon — без оглядки на настройки Java он находит или
скачивает свою Java той версии, что нужна Minecraft выбранной версии (`<data>/java/…`), кладёт её в контекст запуска
(`LaunchContext::javaHome`), ничего не пишет в настройки инстанса и в лог. В настройках Horizon-инстанса нет
вкладки Java и групп, которые читает только Java-игра (Ely.by-патч, нативные библиотеки LWJGL, legacy, загрузчики модов).
Затем:

1. **HorizonBuildTask** выбирает сборку по версии Minecraft и платформе. Для закреплённой сборки нужен точный тег.
   При недоступности сети Automatic берёт последнюю установленную сборку с подходящим `minecraft.version` в `research-lock.json`.
2. **HorizonPrepareStep** — `horizon-prepare --check --output <data>/horizon/resources/<tag>`; если ресурсы не
   готовы, один раз скачивает серверный jar Mojang (`<data>/horizon/server/<версия>/server.jar`, пины из
   `research-lock.json` сборки) и запускает `horizon-prepare --prepare --server-jar <jar> --prism-dir <инстанс>
   --output <ресурсы> --complete --progress json` (с `--java-home` той Java, если она нашлась). Ресурсы общие для
   всех инстансов одной сборки.
   Если в кэше меты лаунчера нет `meta/net.minecraft/<версия>.json` (из него `horizon-prepare` читает описание версии),
   шаг сначала заново качает его через индекс метаданных.
3. **HorizonNativeBuildStep** — если в инстансе включены нативные моды, собирает их в отдельную сборку игры
   (официальный `horizon-launcher native-build` с подписанным SDK или старый `horizon-native-build`, см.
   «Нативные моды»); играет она, а не обычная. Без включённых нативных модов шаг сразу завершается.
4. **HorizonGameStep** — `horizon-client --resources … --game-dir <minecraft/> --home <minecraft/>`, размер окна или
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

Нативные моды — код на Rust, который собирается и запускается без песочницы; о них — раздел «Нативные моды».

Ресурспаки (`resourcepacks/`), шейдеры (`shaderpacks/`), миры, `servers.dat` и `options.txt` — те же, что у
Java выбранной версии, и показываются обычными страницами.

## Нативные моды

Нативный мод — `.hmod` с Rust-кодом в `minecraft/horizon-native-mods/`; включённость, как и у обычных модов, хранится
в `minecraft/horizon-mods.txt`. Перед установкой первого такого мода лаунчер один раз спрашивает разрешение
(`Horizon::askNativeModConsent`, настройка `HorizonNativeModsAllowed`): моды собираются и запускаются без
песочницы, с правами пользователя, и повторно лаунчер не спрашивает. Без разрешения нативный мод не установится.

Лаунчер сам выбирает механизм сборки:

- **Новые официальные сборки** (в архиве игры нет `horizon-native-build`) собираются официальным CLI
  `horizon-launcher native-build --version <tag> --trust-native-code` из подписанного списка сборок
  (`HorizonReleasesUrl`). Лаунчер берёт из списка самый новый `launcher@*` для своей платформы
  (`horizon-launcher-linux-x86_64.tar.gz` или `horizon-launcher-windows-x64.zip`), проверяет `SHA256SUMS` по
  подписи списка и SHA-256 архива. CLI сам скачивает и проверяет подписанный `sdk.json` по полному SHA коммита
  сборки, нужные срезы SDK (`api-source`, `build-data`, `api`, `engine`, `runtime`), Rust из `toolchain.rust`,
  `horizon-mixins` из `mixins.rev` и собирает моды против предсобранного движка — без полной пересборки Horizon.
  На Linux x86_64 используется `x86_64-unknown-linux-gnu`, на Windows — `x86_64-pc-windows-gnu`; на NixOS CLI
  запускается через `nix-shell` с `pkg-config`, `alsa-lib` и `systemd`. Установка Rust, Cargo или SDK вручную не
  нужна. Если нативных модов нет или все выключены, шаг пропускается и запускается обычная сборка игры.
- **Старые сборки и сборки форка** с `horizon-native-build` сохраняют прежний путь: SDK в
  `<data>/horizon/sdk/<tag>`, исходники в `<data>/horizon/source/<tag>.tar.gz`.

Всё, что создаёт официальный CLI, лежит в `<data>/horizon/native/official-horizon-<платформа>/`:

- `releases.json` — последний проверенный подписанный список сборок (в офлайне используется он);
- `versions/<tag>/` — подготовленная копия базовой сборки игры со ссылкой (на Windows — junction, при
  невозможности — копией) на общие ресурсы;
- `native/` — собственный кэш CLI: SDK, Rust, `horizon-mixins`, `prebuilt-build/` и `build.log`;
- `versions/native-<commit>-<hash>/` — готовые сборки с модами и `native-mods.json`;
- `<hash-набора>.json` — квитанция кэша (`version` и SHA-256 клиента и библиотек);
- `build.log` — весь вывод сборки; подробный лог CLI — `native/build.log`.

Ключ кэша включает SHA-256 CLI и `sdk.json`, тег сборки, SHA-256 `research-lock.json` базовой сборки и SHA-256
всех включённых `.hmod`. При совпадении ключа и целостности файлов (проверяются `native-mods.json`: база, коммит
Horizon, версия Minecraft, Rust, ревизия mixins, список и хэши библиотек; хэш `sdk.json` сверяется с подписанным
списком) сборка переиспользуется без запуска CLI и без сети — в том числе в режиме «Автономно». Изменение любого
включённого мода, зависимостей, CLI, SDK или версии игры пересобирает результат. Ошибка самого мода выводится с
кодом и путём к `build.log` (например, `E_INVALID_BINDING` у Zoof Graphics 0.1.1 на `0ee5716`).

### horizon-native-build

Утилита лежит в сборке игры рядом с `horizon-client`; шаг запускает её так:

```
horizon-native-build --build <сборка игры> --resources <ресурсы> --sdk <prebuilt> --source <исходники.tar.gz>
    --home <minecraft/> --work <data>/horizon/native
```

`--revision` необязателен: по умолчанию берётся коммит из `horizon-prebuilt.json` в `--sdk`, но он должен быть
полным 40-символьным хешем. Всё, что сборка сохраняет, идёт в `--work` (он же `HORIZON_LAUNCHER_HOME`); входные
файлы линкуются жёстко и не меняются.

Вывод — по одному JSON-объекту на строку: `{"label", "stage", "fraction"}` — прогресс (лаунчер показывает
`label` и полосу по `fraction`), последняя строка — `{"built": "<папка>"}` с собранной игрой. При ошибке код
выхода 1, а последняя строка — `{"error": "<текст>"}`: её лаунчер пишет в лог и показывает как причину падения.
Собранная папка должна быть установленной сборкой (`.installed` и `horizon-client`), иначе запуск падает.

### Моды под другие сборки Horizon

Каждый нативный мод закреплён на коммите upstream Horizon (`[native] horizon = "…"` в `horizon-mod.toml`; в каталоге
на ноябрь 2026 — 10 разных коммитов). Наши сборки — коммиты форка, на которых не закреплён ни один мод. Лаунчер
Horizon в таком случае проверяет совместимость по подписанному индексу SDK, а developer-версия (наш путь) отказывает
сразу. Поэтому `horizon-native-build` включает `native_mods::try_other_pins`: мод с чужим пином собирается как
«подходящий», компиляция — последняя проверка, а не собравшийся мод выключается из сборки, остальные собираются
(в логе: «Made for other Horizon versions, tried on this one: …»). Проверено в CI форка (`zoof-native-e2e.yml`):
`skins_3d` (пин `0a875da`, 3 mixins) собирается на сборке `nightly-2026-12-03-c5a34fd` утилитой из коммита `7c2220d`
за 29 с. Релизы до `7c2220d` такие моды ещё отклоняют.

### Системные пакеты на Linux

Сборке нативных модов на Linux нужны C-компилятор, `pkg-config` и файлы разработки ALSA и libudev (Debian/Ubuntu:
`build-essential pkg-config libasound2-dev libudev-dev`); без них `horizon-native-build` падает со списком того, чего
нет. На NixOS они видны только внутри `nix-shell`, поэтому лаунчер там запускает утилиту через
`nix-shell --extra-experimental-features 'nix-command flakes' [-I nixpkgs=flake:nixpkgs] -p pkg-config alsa-lib systemd
--run 'exec …'` (`-I` — если в `NIX_PATH` нет своего `nixpkgs`) с окружением без библиотек AppImage
(`CleanEnviroment`). Пакеты скачиваются из кэша Nix один раз.

### horizon-mixins

Моды с `[[native.mixin]]` (в каталоге — `uses_mixins`, например `skins_3d`) сборка Horizon собирает утилитой
`horizon-mixins`, которую сама качает с релизов `horizon-rust/horizon`, — их больше нет. Поэтому перед сборкой
`HorizonNativeBuildStep::prepareMixins` один раз качает с зеркала (`HorizonSdkMirror`) `Horizon-Mixins-Linux-x64.tar.gz` или
`Horizon-Mixins-Windows-x64.zip`, сверяет с зашитым SHA-256 и кладёт `native/tools/e59da9094f0c/patched-52eaeef7cac1/bin/horizon-mixins`(`.exe`)
в `<data>/horizon/native` — туда, где сборка ищет утилиту своего пина (ревизия `e59da9094f0c`, патч `52eaeef7cac1`).
Linux x86_64 и Windows x64; на Windows — только если путь к данным лаунчера из ASCII без пробелов (иначе сборка
Horizon переносит свой дом в ProgramData). Если архив не скачался или он другой, в лог пишется предупреждение, моды без mixins всё равно
собираются, а моды с mixins падают с ошибкой сборки.

## Каталог модов

Пустое поле `HorizonModIndexUrl` включает автоматический выбор: для 26.4.1 используется
`https://horizon-rust.github.io/horizon-mods/index.json`, для 26.3 — `https://horizon-mirror.nikitagrimm.de/mods/index.json`.
Введённый вручную адрес имеет приоритет. Выбранный индекс — источник
**Horizon** в стандартных окнах загрузки (`HorizonMirrorAPI`, провайдер `ResourceProvider::HORIZON`, загрузчик
`ModLoaderType::Horizon`). У Horizon-инстанса окно «Скачать моды» по умолчанию показывает только его (моды Modrinth и CurseForge
для Java к Horizon не подходят); в окнах ресурспаков и шейдеров он идёт первым рядом с Modrinth и CurseForge.
Файл сверяется с SHA-256 из индекса.

**GitHub Releases без индекса.** В «Пользовательские источники» можно добавить URL GitHub-репозитория (по одному на
строку), например `https://github.com/owner/repo`. Лаунчер читает последний стабильный Release, скачивает метаданные
каждого `.hmod` из `horizon-mod.toml` и показывает моды на вкладке пользовательских источников. Поддерживаются также
обычные URL индексов; отдельный `index.json` для GitHub-репозитория не нужен.

World Atlas поставляется таким способом из `zoof-cmd/world-atlas-horizon`. Он требует Minecraft 26.3, Horizon
`nightly-2026-12-13-83fb8bb` и Horizon Core API `0.1.x`; Core API устанавливается отдельно.

**Обновление индекса.** В окнах загрузки модов, ресурспаков и шейдеров Horizon есть кнопка «Refresh index».
Она сбрасывает кэш `HorizonMirrorAPI` и повторно скачивает индекс с текущего URL из настроек. URL меняется в
«Настройки → API → Horizon mod index».

**Свои источники модов.** В «Настройки → API → Horizon» можно указать дополнительные URL индексов модов
(`HorizonCustomModSources`, по одному на строку). Если список не пуст, в окне «Скачать моды» появляется вкладка
**Custom sources** с модами из этих источников. Для зеркал поддерживается JSON с `mirror_base` и `mods`.
Источники могут публиковать native-моды (`kind: "native-mod"`, `runtime: "native"`) с SHA-256 и точными требованиями
к версии игры/Horizon. Проверка обновлений сверяет установленные Horizon-моды со всеми настроенными индексами, а не
только с основным каталогом.

**PlayHorizon.** В «Настройки → API → Horizon» нажмите «Добавить PlayHorizon» и сохраните настройки.
Заново откройте «Скачать моды → Custom sources». Кнопка добавляет
`https://horizon-rust.github.io/horizon-mods/index.json` в список дополнительных источников.
Во вкладке модов доступны обычные `.hmod` для Minecraft 26.4.1 и 26.3 с API 0.2.
Лаунчер пропускает отозванные проекты, версии и файлы, а также нативные моды,
для которых нельзя подтвердить совместимость с выбранной сборкой.
Чтобы отключить каталог, удалите эту строку и сохраните настройки.
Ссылка [playhorizon.dev/mods](https://playhorizon.dev/mods) открывает веб-каталог в браузере.

**Проверка обновлений.** Кнопка «Проверить обновления» в контекстном меню модов работает и для Horizon
(`HorizonCheckUpdate`). Версии из индексов сверяются по SHA-256 или номеру версии; GitHub-источники — по `.hmod` из
последнего стабильного Release. Если найдена более новая версия, лаунчер предлагает скачать её.

## Настройки

«Настройки → API → Horizon»: список сборок (`HorizonReleasesUrl`), канал сборок (`HorizonChannel`: Stable или
Nightly), URL индекса модов (`HorizonModIndexUrl`), зеркало SDK для нативных модов (`HorizonSdkMirror`). Пустое
поле — значение по умолчанию.

## Сборки Horizon

Лаунчер проверяет подпись Ed25519 списка `https://dl.playhorizon.dev/dist/releases.json` ключом эпохи 1.
Старая настройка `HorizonBuildsRepo` игнорируется. Перед загрузкой архива проверяются SHA-256 файла
`SHA256SUMS` и совпадение записи архива с подписанным списком. Перед распаковкой сверяются размер и SHA-256 архива.

Nightly выбирает последнюю сборку. Stable предпочитает релиз новее `v0.2.97`, иначе берёт последнюю
Nightly за самую свежую неделю, включая текущую. Для 26.3 сейчас опубликованы лишь сведения об SDK:
нужна ранее установленная игровая сборка.

## Раскладка данных

```
<data>/horizon/builds/<tag>/          сборка игры (+ .installed)
<data>/horizon/resources/<tag>/       подготовленные ресурсы
<data>/horizon/sdk/<tag>/             prebuilt-игра для нативных модов
<data>/horizon/source/<tag>.tar.gz    исходники сборки для нативных модов
<data>/horizon/native/                дом horizon-native-build: тулчейн, кэши, собранные версии,
                                      native/tools/<пин>/…/horizon-mixins
<data>/horizon/.download/, builds/.download/  временные загрузки (удаляются после установки, ошибки или отмены)
<data>/horizon/server/<версия>/server.jar серверный jar Mojang для подготовки
instances/<имя>/minecraft/            папка игры: saves, options.txt, horizon-mods*, logs, …
```

Старые сборки удаляются после установки новой (`Horizon::pruneUnusedBuilds`): остаются три самые свежие на каждую версию Minecraft (при ручной очистке — одна) и все,
на которых закреплён какой-нибудь инстанс (версия в его `patches/rs.horizon.json`); вместе со сборкой удаляются её
ресурсы, SDK и архив исходников. Пока запущен любой инстанс, ничего не удаляется. Собранные версии с нативными
модами в `native/` лаунчер не трогает.

## Тесты

`HorizonModFiles`, `HorizonModManifest`, `HorizonModIndex*`, `HorizonModFolderModel`, `HorizonGameLaunch`
(JSON сессии), `HorizonElyDiscovery`, `HorizonMirrorAPI`, `HorizonReleasePick` (выбор релиза канала),
`HorizonVersionList` (список сборок и `playableReleases`).
