# Horizon в ElyHorizon

## Что это и как устроено

ElyHorizon — форк ElyPrismLauncher с поддержкой инстансов Horizon (Minecraft: Java Edition 26.3, переписанный на Rust).

Разделение ролей:

- **ElyPrism** — это UI (форк Prism Launcher): окна, страницы, браузер модов, менеджер инстансов.
- **Официальный `horizon-launcher`** — это backend. ElyPrism не запускает игру сам, а вызывает `horizon-launcher` как внешний процесс через его CLI.

Запуск инстанса — либо прямой вызов `horizon-client` (шаг `HorizonGameStep`), либо `horizon-launcher play` (шаг `HorizonProcessStep`); режим выбирает `HorizonInstance::createLaunchTask` по настройке `HorizonUsePrismAccounts`. Рабочая папка и окружение задаются лаунчером.

## Запуск инстанса

Тип инстанса — Horizon. При создании регистрируется настройка `HorizonVersion` (по умолчанию `latest`). Эта версия показывается в строке состояния как «Horizon (Minecraft 26.3, Rust) - <версия>».

Запуск происходит в одном из двух режимах:

**Прямой запуск (`HorizonUsePrismAccounts=true`)**:
- Игра запускается напрямую через `horizon-client` с аккаунтом, выбранным в ElyPrismLauncher.
- Microsoft и Ely.by: клиенту передаётся флаг `--session-stdin`, JSON сессии пишется в его стандартный ввод, после чего ввод закрывается; токен не пишется на диск и не попадает в командную строку.
- Для Ely.by аккаунтов запускается локальный HTTP сервер на `127.0.0.1` для endpoint'ов `join`/`hasJoined`/`getProfileById` и разрешённых URL скинов.
- Offline использует переменную окружения `HORIZON_PLAYER_NAME`.

**Через backend (`HorizonUsePrismAccounts=false`)**:
- Запуск идёт через `horizon-launcher play` как внешний процесс.
- Horizon использует свой собственный Microsoft sign-in (вызывается через страницу Backend).

Backend для прямого запуска ищется в таком порядке (`HorizonInstance::backendExecutable`):

 1. Глобальная настройка `HorizonLauncherPath`, если задана.
 2. Локально установленный лаунчером бинарник `<backendRoot>/bin/horizon-launcher`, если он исполняемый.
 3. Переменная окружения `HORIZON_LAUNCHER`.
 4. `horizon-launcher`, найденный в `PATH`.

Если ничего не найдено, запуск завершается с фатальной ошибкой.

### Выбор версии

При прямом запуске версия определяется в таком порядке:
1. `instances.json`: поле `version` записи `horizon` (или единственной записи).
2. `settings.json`: поле `selected`.
3. Самая свежая полностью установленная версия в `versions/` (есть `.installed` и исполняемый `horizon-client`) по времени изменения `.installed`. Подходят `nightly-*`, `native-*` и `developer-*`.

У выбранной версии должны быть `.installed`, исполняемый `horizon-client` и подготовленные ресурсы, иначе запуск завершается понятной ошибкой.

Онлайн-установка на странице Backend запускает `horizon-launcher install <TAG>`, где `<TAG>` вводится в диалоге (по умолчанию `latest`).

## Создание инстанса

Тип инстанса — Horizon. При создании регистрируется настройка `HorizonVersion` (по умолчанию `latest`). Эта версия показывается в строке состояния как «Horizon (Minecraft 26.3, Rust) - <версия>».

Backend для запуска ищется в таком порядке (`HorizonInstance::backendExecutable`):

 1. Глобальная настройка `HorizonLauncherPath`, если задана.
 2. Локально установленный лаунчером бинарник `<backendRoot>/bin/horizon-launcher`, если он исполняемый.
 3. Переменная окружения `HORIZON_LAUNCHER`.
 4. `horizon-launcher`, найденный в `PATH`.

Если ничего не найдено, запуск завершается с фатальной ошибкой.

## Глобальные настройки

Страница Settings → Horizon (`HorizonSettingsPage`) задаёт четыре глобальные настройки:

- **Использовать аккаунты Prism** (`HorizonUsePrismAccounts`, по умолчанию `true`). Включает/выключает прямой запуск через `horizon-client` с аккаунтом из ElyPrismLauncher.
- **Путь к `horizon-launcher`** (`HorizonLauncherPath`, по умолчанию пусто). Пусто = автопоиск backend в порядке из раздела «Создание инстанса» (свой backend инстанса → `HORIZON_LAUNCHER` → `PATH`). Есть кнопка «Browse…» для выбора файла.
- **URL индекса модов** (`HorizonModIndexUrl`, по умолчанию `https://horizon-mirror.nikitagrimm.de/mods/index.json`).
- **Зеркало SDK** (`HorizonSdkMirror`, по умолчанию `https://horizon-mirror.nikitagrimm.de`) — используется только для native-build (см. `HORIZON_SDK_BASE`).

У URL-полей есть кнопка «Reset to default», возвращающая значение по умолчанию. URL принимаются только как `http`/`https` с непустым хостом; при некорректном значении показывается предупреждение, а прежнее значение сохраняется.

## Раскладка папок инстанса

- `horizon/` — игровой корень (`gameRoot`), он же `HORIZON_HOME`. Внутри:
  - `horizon-mods/` — моды (`hmod` для wasm-модов, иначе файл мода).
  - `horizon-native-mods/` — нативные моды (`<id>.hmod`).
  - `resourcepacks/` — ресурспаки.
  - `shaderpacks/` — шейдеры и шейдерпаки.
  - `horizon-mods.txt` — файл включения/выключения модов (строки `mod.<id>:true|false`).
  - `saves/`, `logs/` — миры и логи (логи читаются из `horizon/logs`).
- `horizon-backend/` — корень backend (`backendRoot`), он же `HORIZON_LAUNCHER_HOME`. Содержит `bin/horizon-launcher` и `versions/`.

Маршруты установки задаются в `HorizonModIndex::installRoute` (пути относительно `gameRoot`):

- NativeMod → `horizon-native-mods/<id>.hmod`;
- Mod (wasm) → `horizon-mods/<id>.hmod`;
- Mod (прочее) → `horizon-mods/<file>`;
- ResourcePack → `resourcepacks/<file>`;
- Shader / ShaderPack → `shaderpacks/<file>`;
- DataPack → не устанавливается в папку инстанса (`RequiresWorld`), ставится в мир.

## Переменные окружения

`HorizonInstance::backendEnvironment` формирует окружение для backend:

- `HORIZON_HOME` = `horizon/` (игровой корень).
- `HORIZON_LAUNCHER_HOME` = `horizon-backend/`.
- `HORIZON_LAUNCHER_NO_SELF_UPDATE` = `1` — backend не обновляет себя сам.
- `HORIZON_SDK_BASE` — задаётся только для native-build; по умолчанию `https://horizon-mirror.nikitagrimm.de`, переопределяется глобальной настройкой `HorizonSdkMirror`.

Токены Prism/Ely в backend не передаются: из системного окружения удаляются все переменные, начинающиеся с `INST_`, а также все, содержащие (без учёта регистра) `TOKEN`, `PASSWORD` или `SECRET`. Так Java-креды лаунчера не утекают в Horizon.

Переменные инстанса (`getVariables`): `INST_NAME`, `INST_ID`, `INST_DIR`, `INST_MC_DIR`, `HORIZON_HOME`.

## Установка backend

`HorizonRuntimeInstallTask` устанавливает runtime из offline-архива.

- Поддержка только **Linux x86_64**: на других ОС и на архитектуре, отличной от `x86_64`, задача завершается ошибкой.
- Работа идёт в staging-каталоге `.stage` внутри `backendRoot`.
- Проверки SHA-256:
  - сам offline-архив сверяется с `setExpectedSha256`, если хеш задан;
  - внутри архива (`Horizon-Offline-Linux-x64/assets/`) хеши `horizon-launcher-linux-x86_64.tar.gz` и `horizon-linux-x86_64.tar.gz` берутся из `launcher-SHA256SUMS` и `game-SHA256SUMS` и сверяются с файлами.
- Версия (nightly) читается из первой строки `README.txt`.
- Лаунчер распаковывается в `bin/`, ему выставляются права на исполнение; игровой runtime переносится в `versions/<nightly>/` с маркерами `.installed` и `.horizon-game-architecture.json` (`{"requested":"x64","binary":"x64"`).
- Если версия уже установлена (есть `.installed` и бинарник), задача завершается успешно без переустановки.

Онлайн-установка версии выполняется самим backend через CLI `horizon-launcher install <TAG>` (tag вида `v2026.10.13` или `latest`).

## Браузер модов

Страница `HorizonModsPage` работает с каталогом зеркала.

- Индекс качается по глобальной настройке `HorizonModIndexUrl` (по умолчанию `https://horizon-mirror.nikitagrimm.de/mods/index.json`); максимальный размер индекса — 16 МиБ (`HorizonModIndex::MaxIndexSizeBytes`). Поле `mirror_base` в индексе обязано быть `http(s)`-URL с непустым хостом, иначе индекс не загружается.
- Поиск по имени, id, summary, авторам, категориям и тегам; фильтр по типу (Native mod, Mod, Resource pack, Shader, Datapack).
- Установка: файл качается с `mirror_base + /files/ + <file>` и проверяется по SHA-256 из индекса (`ChecksumValidator`).
- Датапаки не ставятся в папки инстанса: при установке выбирается мир, и файл кладётся в `datapacks/` этого мира.
- Включение/выключение (`Enable`/`Disable`) доступно только для `Mod` и `NativeMod`; состояние пишется в `horizon-mods.txt` (`mod.<id>:true|false`).

## Нативные моды и native-build

- Нативный мод содержит машинный код и **выполняется без песочницы**. При установке нативного мода страница показывает предупреждение и требует явного подтверждения (по умолчанию кнопка «Нет»).
- Сборка нативных модов — `horizon-launcher native-build`: компилирует flat Rust-проекты мода под точную ревизию Horizon инстанса. **Не песочница**: код мода выполняется с правами пользователя.
- Для сборки/установки native-кода требуется явное доверие (`--trust-native-code` в CLI; отзывается в настройках backend).
- `HORIZON_SDK_BASE` (см. выше) задаёт зеркало SDK для native-build.

## Тесты

- `HorizonModIndex` (`tests/horizon/HorizonModIndexTest.cpp`) — загрузка валидного индекса, лимит размера, поиск, фильтр по типу, маршруты установки, URL скачивания и пропуск некорректных модов.
- `HorizonModIndexExtra` (`tests/horizon/HorizonModIndex_test.cpp`) — отказ на плохом JSON и несовпадении `count`, поиск/фильтр, маршруты установки, percent-encoding в URL, пропущенные записи и проверка лимита размера.
- `HorizonModFiles` (`tests/horizon/HorizonModFilesTest.cpp`) — `isValidId`, включение/выключение модов в `horizon-mods.txt`, сохранение прочих строк и отсутствие путаницы с префиксами id.
- `HorizonRuntimeInstallTask` (`tests/horizon/HorizonRuntimeInstallTaskTest.cpp`) — падение при отсутствующем архиве и при неверном/невалидном SHA-256 (с учётом гейта архитектуры x86_64).

## Ограничения

- Offline-установщик runtime поддерживает только Linux x86_64.
- На ARM/aarch64 offline-установка runtime завершается ошибкой (offline-архив содержит только x86_64-сборки). Запуск через уже установленный внешний `horizon-launcher` (`HorizonLauncherPath`, `HORIZON_LAUNCHER`, `PATH`) этим не ограничен.
- Ely.by: серверы, проверяющие сессию через Ely.by. Не поддерживается signed chat.
- Онлайн-режим: обычные Mojang-серверы. Offline-режим: одиночная игра, LAN и серверы offline-mode.
- Прямой запуск ещё не окончательно протестирован; режим через backend считается стабильным.