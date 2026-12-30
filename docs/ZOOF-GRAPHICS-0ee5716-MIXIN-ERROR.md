# Отчёт: ошибка миксина в Zoof Graphics 0.1.1 на Horizon 0ee5716

## Контекст

Проверка нативного мода `zoof_graphics-0.1.1.hmod` (FSR 1 апскейлинг, плавный зум, Bedrock HUD) на официальной сборке Horizon `nightly-2026-12-28-0ee5716` (полный SHA `0ee5716f88bfaa425dfff7755b64244b5e99f17d`, Minecraft 26.4.1, mixins `4b21053b491513f3991272cca1898e39889de06c`).

Лаунчер Zoof (`11.1.2-zoof.24-dev`, коммит `0590779`) успешно:
- скачал и проверил подписанный `sdk.json` для коммита `0ee5716`;
- скачал срезы SDK (`api-source`, `build-data`, `api`, `engine`, `runtime`) и Rust 1.99.1;
- собрал `horizon-mixins` (ревизия `4b21053b`);
- применил миксины и дошёл до ошибки самого мода.

## Ошибка

```
code: E_INVALID_BINDING
message: one explicit binding is required per helper parameter
file: .../prebuilt-build/rustc-0ee5716f88bf-.../patch-mods/zoof_graphics/horizon-mixin.toml
mod_id: zoof_graphics
injection_id: spatial
target: horizon_patched_mod_render::render::native_upscale
```

Сгенерированный `horizon-mixin.toml`:

```toml
[compatibility]
horizon_revision = "0ee5716f88bfaa425dfff7755b64244b5e99f17d"

[[injection]]
helper = "src/mixins/spatial.rs"
id = "spatial"
kind = "HEAD"
target = "horizon_patched_mod_render::render::native_upscale"
```

В нём отсутствует раздел `bindings`. Помощник `src/mixins/spatial.rs` объявляет функцию

```rust
fn spatial(frame: &mut mod_render::render::NativeUpscale<'_>) { ... }
```

с одним параметром `frame`. Инструмент `horizon-mixins` требует, чтобы для каждого параметра помощника была явная привязка (`bindings`), например что `frame` получает `&mut *self` (экземпляр цели миксина). Без этого шаг «Применение миксинов» падает с кодом 1, и мод не компилируется.

## Признак, что это ошибка мода, а не лаунчера

- Better Horizon 0.1.1 на той же цепочке сборки (`fbf1ec3`) компилируется и загружается: `libmod_better_horizon.so` виден в карте памяти клиента при запуске.
- Другие нативные моды на `fbf1ec3` тоже собираются без нареканий лаунчера.
- Ошибка возникает на этапе `horizon-mixins`, который запускается официальным SDK сборщиком Horizon; лаунчер только передаёт манифест и показывает причину с путём к `build.log`.

## Что нужно исправить (сессия разработки Better Horizon / Zoof Graphics)

В `horizon-mod.toml` мода `zoof_graphics` добавьте явные привязки для инъекции `spatial`, судя по сигнатуре помощника:

```toml
[[native.mixin]]
id = "spatial"
target = "horizon_patched_mod_render::render::native_upscale"
kind = "HEAD"
helper = "src/mixins/spatial.rs"
bindings = { frame = "&mut *self" }
```

Точные имена параметров и формы привязок сверьте с документацией Horizon `docs/modding/src/concepts/native-route/2-mixins.md` (раздел «bindings») и с заголовком целевой функции `native_upscale` в исходниках Horizon `0ee5716`. После исправления мода повторите проверку через лаунчер — ошибка должна исчезнуть.

## Где смотреть

- Полный вывод сборки: `data/native/build.log` (домашняя папка Horizon CLI кэша) и `build.log` в `~/.local/share/ElyHorizon/horizon/native/official-horizon-linux-x86_64/`.
- Проверка 수행ана в тестовой копии экземпляра `тест` с `HORIZON_LAUNCHER_HOME=/tmp/opencode/zbuild.Yi08G7/data`, без влияния на рабочий профиль пользователя.
