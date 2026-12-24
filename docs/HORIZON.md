# Horizon в Zoof Launcher

[Horizon](https://github.com/horizon-rust/horizon) — Minecraft: Java Edition 26.3, переписанный на Rust. В Zoof Launcher
он встроен напрямую, без `horizon-launcher`: лаунчер сам скачивает сборку игры, готовит её ресурсы из файлов
Minecraft 26.3 и запускает `horizon-client` по контракту Horizon `docs/api/launch-guide.md`.

## Инстанс Horizon

Это обычный инстанс Minecraft 26.3, в котором есть локальный компонент **Horizon** (`patches/rs.horizon.json`,
uid `rs.horizon`, требует `net.minecraft` = 26.3, трейт `horizon`). Компонент виден на странице «Версия», как
загрузчик модов. Инстанс считается Horizon-инстансом, пока этот компонент включён (`Horizon::isHorizon`).

Создание: «Новый инстанс» → «Свой» → Minecraft 26.3 → загрузчик **Horizon**. В списке версий загрузчика первой
идёт «Automatic» (по умолчанию): инстанс играет самую свежую сборку своего канала (`HorizonChannel`). Ниже —
релизы репозитория сборок (`HorizonVersionList`): выбранный закрепляется за инстансом и сам не обновляется.
Версия компонента — тег закреплённой сборки или `latest` (`Horizon::autoBuild`); поменять её можно на странице
«Версия» → «Изменить версию» (`Horizon::setBuild`).

Старые инстансы с `InstanceType=Horizon` переводятся автоматически при загрузке
(`InstanceList::migrateHorizonInstance`): папка `horizon/` становится `minecraft/`, добавляются Minecraft 26.3 и
компонент Horizon. Папка `horizon-backend/` больше не используется, её можно удалить вручную.

## Запуск

Сначала обычные шаги Prism: метаданные, библиотеки и ассеты Minecraft 26.3, аккаунт. Java для Horizon — дело лаунчера:
вместо Java-шагов Prism работает `AutoInstallJava` в режиме Horizon — без оглядки на настройки Java он находит или
скачивает свою Java той версии, что нужна Minecraft 26.3 (`<data>/java/…`), кладёт её в контекст запуска
(`LaunchContext::javaHome`), ничего не пишет в настройки инстанса и в лог. В настройках Horizon-инстанса нет
вкладки Java и групп, которые читает только Java-игра (Ely.by-патч, нативные библиотеки LWJGL, legacy, загрузчики модов).
Затем:

1. **HorizonBuildTask** — выбирает релиз канала `HorizonChannel` (см. «Сборки Horizon») среди последних 50 релизов репозитория из настройки `HorizonBuildsRepo`
   (по умолчанию `horizon-rust/horizon`; можно вписать и ссылку `https://github.com/owner/repo/releases`), скачивает архив своей платформы (`horizon-linux-x86_64.tar.gz` или
   `horizon-windows-x64.zip`), сверяет SHA-256 с `SHA256SUMS`, распаковывает в `<data>/horizon/builds/<tag>`
   (метка готовности — `.installed`). Без сети или при ошибке играет самая свежая уже установленная сборка.
   Закреплённая сборка берётся из `releases/tags/<tag>` (или сразу, если уже установлена); если её не получить,
   запуск падает, а не играет другую.
2. **HorizonPrepareStep** — `horizon-prepare --check --output <data>/horizon/resources/<tag>`; если ресурсы не
   готовы, один раз скачивает серверный jar Mojang (`<data>/horizon/server/26.3/server.jar`, пины из
   `research-lock.json` сборки) и запускает `horizon-prepare --prepare --server-jar <jar> --prism-dir <инстанс>
   --output <ресурсы> --complete --progress json` (с `--java-home` той Java, если она нашлась). Ресурсы общие для
   всех инстансов одной сборки.
   Если в кэше меты лаунчера нет `meta/net.minecraft/26.3.json` (из него `horizon-prepare` читает описание версии),
   шаг сначала заново качает его через индекс метаданных.
3. **HorizonNativeBuildStep** — если в инстансе включены нативные моды, собирает их в отдельную сборку игры
   (`horizon-native-build`, см. «Нативные моды»); играет она, а не обычная. Без включённых нативных модов шаг
   сразу завершается.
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
Java 26.3, и показываются обычными страницами.

## Нативные моды

Нативный мод — `.hmod` с Rust-кодом в `minecraft/horizon-native-mods/`; включённость, как и у обычных модов, хранится
в `minecraft/horizon-mods.txt`. Перед установкой первого такого мода лаунчер один раз спрашивает разрешение
(`Horizon::askNativeModConsent`, настройка `HorizonNativeModsAllowed`): моды собираются и запускаются без
песочницы, с правами пользователя, и повторно лаунчер не спрашивает. Без разрешения нативный мод не установится.

Сборка — шаг **HorizonNativeBuildStep** между подготовкой ресурсов и запуском игры. Без включённых нативных модов
он ничего не делает, и играет обычная сборка. Иначе он собирает моды и подменяет `gameBuild` на собранную версию:
`HorizonGameStep` запускает её. Первая сборка скачивает Rust и компилирует несколько минут, последующие при
неизменённых модах занимают секунды.

### Что скачивается

Один раз на сборку, с GitHub-релиза этой сборки (`HorizonBuildsRepo`, тег выбран `HorizonBuildTask`):

- `horizon-sdk-<platform>.tar.gz` — `prebuilt/` из `tools/prebuilt_game.py build`: prebuilt-игра с
  `horizon-prebuilt.json` (в нём коммит сборки). Лаунчер принимает и одну обёрточную папку;
- `horizon-source.tar.gz` — архив исходников коммита.

Оба файла сверяются по SHA-256 с `SHA256SUMS` того же релиза; при несовпадении скачанное удаляется и запуск
падает. Распакованное хранится в `<data>/horizon/sdk/<tag>`, исходники — в `<data>/horizon/source/<tag>.tar.gz`,
рабочая папка сборки — `<data>/horizon/native` (там Rust-тулчейн, кэши и собранные версии). Скачивание идёт во
временную `<data>/horizon/.download/sdk-<tag>`.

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

### Когда запуск падает

Вместо игры без модов шаг падает с текстом ошибки, если:

- нативные моды включены, но разрешение не дано (`HorizonNativeModsAllowed`);
- инстанс закреплён на сборке, которой нет и которую не скачать (офлайн, релиз удалён);
- в сборке игры нет `horizon-native-build`;
- нужен SDK, а запуск офлайн и SDK ещё не скачан;
- не задан репозиторий сборок (`HorizonBuildsRepo`);
- релиз сборки не найден, в нём нет SDK, исходников или `SHA256SUMS`, скачивание не удалось или SHA-256 не сошёлся;
- `horizon-native-build` не запустился, завершился с ненулевым кодом или не вернул установленную сборку.

### Ограничения

Не каждый релиз содержит SDK для Linux x86_64 и Windows x64 (`horizon-sdk-linux-x86_64.tar.gz`,
`horizon-sdk-windows-x64.tar.gz`). Лаунчер получает SDK, `horizon-source.tar.gz` и `SHA256SUMS`
из релиза выбранного тега. Оба архива должны пройти проверку SHA-256 до распаковки.

Если нативные моды включены и разрешены, а комплекта нет, при онлайн-запуске лаунчер ищет
последний по дате публикации `nightly-*` с игрой, SDK для этой платформы, исходниками и контрольными суммами.
Кнопка «Перейти на Nightly» закрепляет предложенный тег только за текущим экземпляром.
Повторите запуск для загрузки сборки. Отмена сохраняет текущий выбор. При ошибке проверки
контрольных сумм запуск останавливается. Глобальный канал и разрешения на нативный код не меняются.

## Каталог модов

Индекс `HorizonModIndexUrl` (по умолчанию `https://horizon-mirror.nikitagrimm.de/mods/index.json`) — источник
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
Во вкладке модов доступны обычные `.hmod` для Minecraft 26.3 с API 0.2.
Лаунчер пропускает отозванные проекты, версии и файлы, а также нативные моды,
для которых нельзя подтвердить совместимость с выбранной сборкой.
Чтобы отключить каталог, удалите эту строку и сохраните настройки.
Ссылка [playhorizon.dev/mods](https://playhorizon.dev/mods) открывает веб-каталог в браузере.

**Проверка обновлений.** Кнопка «Проверить обновления» в контекстном меню модов работает и для Horizon
(`HorizonCheckUpdate`). Версии из индексов сверяются по SHA-256 или номеру версии; GitHub-источники — по `.hmod` из
последнего стабильного Release. Если найдена более новая версия, лаунчер предлагает скачать её.

## Настройки

«Настройки → API → Horizon»: репозиторий сборок (`HorizonBuildsRepo`), канал сборок (`HorizonChannel`: Stable или
Nightly), URL индекса модов (`HorizonModIndexUrl`), зеркало SDK для нативных модов (`HorizonSdkMirror`). Пустое
поле — значение по умолчанию.

## Сборки Horizon

Сборки Horizon публикуются в официальном репозитории [horizon-rust/horizon](https://github.com/horizon-rust/horizon/releases)
(официальный CI): wasm-std, exporters (Minecraft 26.3 качается
с Mojang по пинам `research-lock.json` и в релиз не попадает), сборка Linux x86_64 и Windows x64 через
`cargo xtask package`, архив исходников, SDK для нативных модов (`horizon-sdk-linux-x86_64.tar.gz` и
`horizon-sdk-windows-x64.tar.gz`, отдельные задачи; без них релиз играет, но нативные моды не собрать). Релиз —
`nightly-<дата>-<sha7>` с `SHA256SUMS`, помечается latest.

Канал выбирается настройкой `HorizonChannel` (`stable` по умолчанию, иначе `nightly`). `Horizon::pickRelease`
берёт нечерновиковые релизы с безопасным тегом, у которых есть ассет платформы, `SHA256SUMS` и дата публикации,
и сортирует их по `published_at`:

- Nightly — самый свежий;
- Stable — самый свежий `stable-*` (не `prerelease`), иначе самый свежий, опубликованный до начала текущей недели
  (понедельник 00:00 UTC), иначе самый свежий.

Stable-релиз выпускает workflow «zoof promote stable» (`zoof-promote-stable.yml`): по тегу `nightly-…` он создаёт
`stable-<дата>-<sha>` на том же коммите, скачав файлы Nightly и проверив их по `SHA256SUMS`.

## Раскладка данных

```
<data>/horizon/builds/<tag>/          сборка игры (+ .installed)
<data>/horizon/resources/<tag>/       подготовленные ресурсы
<data>/horizon/sdk/<tag>/             prebuilt-игра для нативных модов
<data>/horizon/source/<tag>.tar.gz    исходники сборки для нативных модов
<data>/horizon/native/                дом horizon-native-build: тулчейн, кэши, собранные версии,
                                      native/tools/<пин>/…/horizon-mixins
<data>/horizon/.download/, builds/.download/  временные загрузки (удаляются после установки, ошибки или отмены)
<data>/horizon/server/26.3/server.jar серверный jar Mojang для подготовки
instances/<имя>/minecraft/            папка игры: saves, options.txt, horizon-mods*, logs, …
```

Старые сборки удаляются после установки новой (`Horizon::pruneUnusedBuilds`): остаются три самые свежие и все,
на которых закреплён какой-нибудь инстанс (версия в его `patches/rs.horizon.json`); вместе со сборкой удаляются её
ресурсы, SDK и архив исходников. Пока запущен любой инстанс, ничего не удаляется. Собранные версии с нативными
модами в `native/` лаунчер не трогает.

## Тесты

`HorizonModFiles`, `HorizonModManifest`, `HorizonModIndex*`, `HorizonModFolderModel`, `HorizonGameLaunch`
(JSON сессии), `HorizonElyDiscovery`, `HorizonMirrorAPI`, `HorizonReleasePick` (выбор релиза канала),
`HorizonVersionList` (список сборок и `playableReleases`).
