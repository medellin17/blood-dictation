# План: нативный компактный OSD вместо Python/GTK4 fallback

> Status: готов к реализации (ревью `opencode-go/hy4-flash#high`, 5 проходов, pass)
> Архитектурный уровень: ARCH-2 (новый рендер за существующим seam'ом `UiBridge`)
> `SPEC.md`/`PLAN.md` не трогаются по `AGENTS.md` (архив предыдущей задачи).

## Зачем?

На Arch без Omarchy `UiBridge.spawn` не находит резидентный
`$XDG_RUNTIME_DIR/blood-dictation-osd.sock` и на каждую диктовку запускает
`python3 deploy/blood-overlay.py` (GTK4 + gtk4-layer-shell + Cairo + LD_PRELOAD).
**ПОДТВЕРЖДЕНО:** PSS такого процесса ~47 МБ на время сессии против ~4 МБ PSS
резидентного Quickshell-плагина в Omarchy. Это крупнейший остаток RAM после
плотной сборки v0.1.1 (демон ~4.1 МБ PSS, трей ~2 МиБ PSS по
`docs/perf-baseline.md:195-196`).

Цель: OSD с тем же видом и контрактом, но **≤10 МБ PSS** (цель, проверяется
замером, не фактом из стека) и без Python/GTK/GLib.

## Что меняется / что не меняется

- **Не меняется:** резидентный Omarchy-плагин, legacy `--tui`, `Daemon`,
  доставка текста, трей, systemd-юниты, бинарный протокол кадров на fallback-сокете.
- **Меняется:**
  - fallback-ветка `UiBridge.spawn`: вместо `python3 <script>` запускается
    нативный `blood-overlay` по **единому пути** `<dir>/deploy/native-osd/blood-overlay`
    (где `<dir>` — каталог бинарника демона из `argv[0]`).
  - `UiBridge.error()` переоткрывает OSD после `close()` не только для
    резидентного сокета, но и для fallback, чтобы ошибка финализации была видна
    и без Omarchy.
  - `PKGBUILD`: `makedepends`/`depends`, сборка `make -C deploy/native-osd`,
    установка бинарника в `/usr/lib/blood-dictation/deploy/native-osd/blood-overlay`
    (совпадает с `<dir>/deploy/native-osd/blood-overlay` при `ExecStart=/usr/lib/blood-dictation/blood_dictation`).
- **Docs/ADR delta:** `ARCHITECTURE.md`, `OPERATIONS.md`, `README.md`,
  `PACKAGING.md`, `AGENTS.md`, `SYSTEM_INVARIANTS.md` (инвариант 9 — чеклист),
  `docs/wire-contract.md` (§9.3), `deploy/hyprland-bind.conf`,
  `CHANGELOG.md`, `INDEX.md`; ADR не требуется (граница `UiBridge` не меняется).

## Architecture (ARCH-2)

1. **Fit/reuse.** `UiBridge.spawn` (`src/uibridge.blood:117-223`) отделяет демона
   от рендера через `osd_resident_socket_path()` и `tui_socket_path()`; OSD-протокол
   общий для рендеров (`ARCHITECTURE.md:93-95`). **Канон визуала — резидентный
   плагин `deploy/omarchy-plugin/blood-dictation/Service.qml`**: пилюля
   184/216/392×40, `tailText()` (хвост ≤110 символов), 9 столбиков волны по `'L'`,
   таймер, каретка, ✕-отмена, карточка ошибки, цвета из темы. Отличие от
   `blood-overlay.py` (полный прокручиваемый текст в `Gtk.ScrolledWindow`)
   отбрасывается conscious choice: единый вид на Omarchy и без неё.
   Циклов и дублирования состояния нет: владелец вида — процесс `blood-overlay`,
   источник кадров — демон.
2. **Границы и контракт (сверено с `src/uibridge.blood:380-429`).** Fallback
   получает **сырые бинарные кадры**, не hex:
   - клиент → демон: `0x41` ('A') attach; при ✕ клиент →
     `$XDG_RUNTIME_DIR/blood-dictation.sock`: `0x02` (cancel);
   - демон → клиент: `'S' + state:u8 + len:u32le + text`,
     `'I'/'D'/'E'/'C' + len:u32le + text`, `'L' + level:u8`.
     Hex-транспорт (`ui_write_hex`) используется **только** при
     `resident == true` (`src/uibridge.blood:388-392`) и не трогается.
   Deletion test: удаление `deploy/native-osd/` не ломает `blood check/lint/test`
   (тесты изолированы от файловой системы, см. Карточка 3) и Omarchy-путь.
3. **Состояние и инварианты.** Инвариант 9 (`SYSTEM_INVARIANTS.md:21`):
   слой `overlay`, `keyboard_interaction = none` (требует `zwlr_layer_shell_v1`
   версии ≥4), цвета из темы Omarchy при наличии
   `~/.local/state/omarchy/current/theme/colors.toml`, иначе Tokyo Night;
   поверхность только на сессию; ✕ отменяет без вставки. Единственный писатель
   вида OSD — процесс `blood-overlay`; ключ и текст в его логи не попадают.
4. **Развитие.** Точка расширения — `deploy/native-osd/` (C-рендер + вендоренный
   XML протокола). Следующее изменение — общий резидентный OSD для всех
   wlroots-композиторов без правки `UiBridge`.
5. **Revisit.** Решение перестаёт быть верным, если: (а) замер PSS >10 МБ —
   тогда переходим к софтверному рендеру с вшитым кириллическим шрифтом
   (решение принимается по факту замера в Карточке 1, не откладывается);
   (б) композитор не поддерживает `zwlr_layer_shell_v1` ≥4 (OSD не показывается,
   текст остаётся в буфере — деградация с диагностикой от рендера);
   (в) Blood получит собственный Wayland-клиент.
6. **Бюджет и проверки.** Цель: бинарник ≤100 КБ, PSS ≤10 МБ
   (`/proc/<pid>/smaps_rollup`), ≤30 fps анимации только во время сессии,
   0 процессов в IDLE. Команды: `make -C deploy/native-osd`,
   `blood check && blood lint && blood test`, `makepkg -f` из `/tmp/blood-pkg`,
   живой null-sink прогон + `grim` + `smaps_rollup`.
7. **Docs/ADR delta:** см. выше; ADR не нужен.

## Решение и альтернативы

**Выбрано:** рендер на C99 (`deploy/native-osd/osd.c`), один бинарник
`blood-overlay`, `libwayland-client` + `zwlr_layer_shell_v1` (≥v4) + `wl_shm`
+ `cairo` (image surface, `cairo-ft` для текста) + `freetype2`. Протокол
`wlr-layer-shell-unstable-v1.xml` вендорится в репозитории (~10 КБ; его нет в
`/usr/share/wayland-protocols`), C-заголовок и `.c` генерируются
`wayland-scanner` из пакета Arch `wayland` при сборке.

**Честно о зависимостях:** `libcairo.so.2` в Arch имеет `DT_NEEDED`
`libfontconfig.so.1`, `libX11.so.6`, `libxcb*`, `libpixman-1.so.0`
(ПОДТВЕРЖДЕНО `readelf -d`). «Без fontconfig» неверно; корректная формулировка —
**без GTK/GDK/Pango/GLib**, а `≤10 МБ PSS` — цель, которую нужно измерить.
Рантайм-зависимости пакета: `wayland`, `cairo`, `freetype2`, `ttf-liberation`.

| Альтернатива | Почему отклонена |
|---|---|
| Blood FFI к `libwayland-client` | В Blood `v0.0.25` нет Wayland-пакета; `std.ffi` даёт `CFn`/`Ptr`, но listener-колбэки, variadic `wl_proxy_marshal` и event-loop требуют громоздкого FFI-слоя с высоким риском; рантайм Blood в этом процессе не даёт выигрыша |
| Переиспользовать Quickshell-плагин без Omarchy | Quickshell тянет Qt (~50 МБ PSS) — нет выигрыша |
| Софтверный рендер + вшитый 8×16 кириллический шрифт | Экономит ещё ~3–5 МБ, но требует встроить шрифт и писать текстовый рендер; **запасной план при провале замера ≤10 МБ**, не основной путь |

Допущение: Hyprland (wlroots) поддерживает `zwlr_layer_shell_v1` ≥4, `wl_shm`
ARGB8888/XRGB8888 и `wl_pointer`. На композиторе без layer-shell OSD не
появляется, текст всё равно копируется в буфер.

## Карточки

### Карточка 1. Каркас нативного layer-shell OSD

Type: exploratory (первое использование `wayland-scanner`, `wl_shm` и Cairo в проекте)

**Зачем?** Заменить тяжёлый GTK4-процесс минимальным окном layer-shell.

**Что?** `deploy/native-osd/{osd.c,protocol/wlr-layer-shell-unstable-v1.xml,Makefile}`:
registry → `wl_compositor`, `wl_shm`, `wl_seat`, `wl_output`, `zwlr_layer_shell_v1`
(версия ≥4; при <4 — выход с диагностикой в stderr); `zwlr_layer_shell_v1_get_layer_surface`
в слое `overlay`, якорь `bottom`, `set_keyboard_interactivity(..., NONE)`,
`exclusive_zone = 0`, `margin.bottom = 67` (**логические px surface, без умножения
на scale**), центрирование по ширине карточки; выбор монитора через
`hyprctl monitors -j` (поле `focused: true`; при отказе — первый `wl_output`),
`scale` берётся из `wl_output.scale` после `wl_output.done`.
Вендорится upstream `wlr-layer-shell-unstable-v1.xml` **v4** (символы
`zwlr_layer_surface_v1_set_keyboard_interactivity` /
`ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE`, сверено с
`/usr/include/hyprland/protocols/wlr-layer-shell-unstable-v1.hpp:59,249`).
Жизненный цикл Wayland (обязательно):
- после `zwlr_layer_shell_v1_get_layer_surface` и настройки состояния выполнить
  **начальный `wl_surface.commit` без буфера** (по контракту layer-shell /
  `layer_surface_role_commit`: только он вызывает первое `configure`);
  `wl_surface.attach` с буфером — строго после первого
  `zwlr_layer_surface_v1.configure(serial,w,h)` и `ack_configure(serial)`;
  на каждый `configure` пересоздать буфер под физические `(w*scale, h*scale)`,
  выставить `wl_surface.set_buffer_scale(scale)` и пересчитать
  `wl_surface.set_input_region` + координаты ✕ под новую ширину карточки
  (184/216/392, ошибка); маржины и `input_region` — в логических px;
- `memfd_create` → `wl_shm_pool` → `wl_buffer`, страйд через
  `cairo_format_stride_for_width`, формат ARGB8888 с fallback XRGB8888;
  2 буфера (double-buffer), повторное использование буфера **только после
  `wl_buffer.release`**; закрытие всех fd на каждом пути выхода;
- единый event loop: `wl_display_prepare_read` → `poll` (wl_display fd +
  IPC-сокет) → `wl_display_read_events` + `wl_display_flush`, без lost wakeup;
- `zwlr_layer_surface_v1.closed`, `wl_registry` global_remove, EOF IPC-сокета
  или `'C'` → чистый выход.

**Как проверить?**
- `make -C deploy/native-osd` (`gcc -Wall -Wextra -Werror`, `wayland-scanner`)
  собирает `blood-overlay` ≤100 КБ без предупреждений.
- Живая сессия на Hyprland: `grim` показывает пилюлю снизу по центру;
  `/proc/<pid>/smaps_rollup` PSS ≤10 МБ (если >10 МБ → Revisit (а) до карт. 2);
  `hyprctl activewindow -j` до/после не меняется; исходный код содержит
  `set_keyboard_interactivity(..., ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE)`,
  `ack_configure`, `set_buffer_scale` и проверку версии ≥4 (manual review инварианта 9).
- Edge cases: повторный `configure` с другим размером, `wl_buffer.release` до
  повторного коммита, `closed` от композитора, HiDPI scale=2; выбор XRGB8888 при
  отсутствии ARGB8888 проверяется юнит-тестом выбора формата по списку
  `wl_shm.format` (живой композитёр отдаёт ARGB8888, поэтому прогоном не воспроизвести).

### Карточка 2. Бинарный протокол, канон вида и ✕-отмена

Type: exploratory (нет существующего C-кода; требуется детерминированный IPC-тест и выбор канона)

**Зачем?** Сохранить поведение резидентного OSD на Arch без Omarchy, не ломая контракт.

**Что?** Парсер **сырых бинарных кадров** с fallback-сокета (см. Architecture п. 2):
`'S'`, `'I'`, `'D'`, `'E'`, `'C'` с `len:u32le` + UTF-8, `'L' + level:u8`;
жёсткий лимит длины кадра (например, 64 КБ) и строки, отказ от битых/усечённых
кадров без падения; `utf8Decode` (включая 4-байтовые кодовые точки),
`tailText()` ≤110 символов с обрезкой по слову (канон `Service.qml:67-76`),
состояния connecting/recording/working/error, пульс точки, волна из 9 столбиков
по `'L'`, таймер, каретка, карточка `'E'` с dwell ~2 с, ✕-отмена через
`wl_surface.set_input_region` + `wl_pointer` (латч `cancelling` как в
`blood-overlay.py:368-398`) → `0x02` в `$XDG_RUNTIME_DIR/blood-dictation.sock`.
Цвета: простой парсер `colors.toml` (`#rrggbb`), дефолт Tokyo Night.
`stderr` рендера направляется в journal (`std.sys.Stream.Inherit` в
`ui_spawn_inner` для нативного бинарника) — рендер сам пишет диагностику
отсутствия layer-shell/shm, демон её не подменяет.
**Поиск шрифта без fontconfig:** порядок `$BLOOD_OSD_FONT` (если файл есть) →
`/usr/share/fonts/liberation/LiberationSans-Regular.ttf` →
`/usr/share/fonts/TTF/DejaVuSans.ttf` → первый по сортировке `.ttf` в `/usr/share/fonts`,
где `FT_Get_Char_Index(face, 0x42Fu) != 0` (кириллица, U+042F «Я»); `ttf-liberation` добавляется
в `depends` пакета, поэтому на чистом Arch текст гарантирован. `FT_New_Face` +
`cairo_ft_font_face_create_for_ft_face` без вызова fontconfig.

**Как проверить?**
- Интеграционный C-тест `deploy/native-osd/tests.c` на фиктивном Unix-сокете:
  подача байтовых кадров `S/I/D/E/L/C`, hex-строка (транспорт резидентного
сокета) не принимается как валидный кадр,
  усечённый кадр, `len:u32le` > лимита, `'C'` и EOF → выход; проверка `0x02`
  при клике/тестовом вызове cancel; счётчик `/proc/self/fd` стабилен за N сессий.
- Живой null-sink прогон: interim/document обновляются, волна реагирует на `'L'`,
  второй `CTRL+SPACE` закрывает OSD сразу; error-кадр `'E'` держится ~2 с
  (требует правки `UiBridge.error()` из Карточки 3); скриншот сравнить
  с `Service.qml` (геометрия/цвета/хвост текста).

### Карточка 3. Подключение к демону, тест-изоляция и упаковка

Type: mechanical
Files: `src/uibridge.blood`, `src/main_tests.blood`, `src/daemon_tests.blood`, `PKGBUILD`, `deploy/native-osd/Makefile`
Read: `src/uibridge.blood:114-223, 444-511`, `src/daemon_tests.blood:1048-1177`, `src/main_tests.blood:71-73`, `PACKAGING.md`, `OPERATIONS.md`

**Зачем?** Сделать нативный OSD штатным fallback'ом, не сломав тесты и сборку пакета.

**Что?**
- `uibridge.blood`: `overlay_script_path` → `overlay_bin_path(self_path)` =
  `<dir>/deploy/native-osd/blood-overlay` (один путь и в dev, и в пакете;
  относительный argv → `./deploy/native-osd/blood-overlay`). `ui_spawn_inner`
  запускает этот бинарник с `<sock>` аргументом, `stderr` → inherit (в journal).
- **Изоляция тестов:** в `UiFootState` добавить поле `overlay_bin: str`;
  `ui_foot_state_new()` (прод) оставляет `""` → резолвинг `<dir>/...`,
  `ui_foot_state_new_local()` (3 теста `UiBridge.Foot` в
  `src/daemon_tests.blood:1053,1100,1148`) задаёт `"true"` (из PATH, сразу
  выходит как сейчас `python3` без скрипта). Это убирает зависимость
  `blood test` от собранного нативного бинарника. Дополнительный тест с peer,
  который шлёт `'A'` через 150 мс (> старых 100 мс), проверяет новое
  `UI_ATTACH_READ_MS = 500`.
- `UiBridge.error()` (`src/uibridge.blood:281-295`): при `dead == true` заменить
  условие в `:290` на безусловный вызов `ui_open_session(st, .Idle, "")` —
  **не трогая** guard `resident_enabled` внутри `ui_open_session` (`:128-129`).
  Так изоляция тестов сохраняется: `ui_foot_state_new_local()` имеет
  `resident_enabled = false`, пропускает живой OSD-сокет и спавнит
  `overlay_bin="true"`, а в проде открывается резидентный сокет либо нативный
  fallback.
- **Attach-гонка:** `UI_ATTACH_READ_MS` (`src/uibridge.blood:37`, ожидание в
  `ui_lazy_attach:534`) поднять со 100 до 500 мс (вровень с
  `ATTACH_TIMEOUT_MS = 500` в `src/daemon.blood:13`): свежий нативный процесс
  успевает подключиться и послать `'A'` до `ui_wait_peer`, иначе `'E'`-dwell
  после `close()` будет флакичным. Attach ленивый, но `UiBridge.level`
  (`src/main.blood:741,794`) вызывает `ui_lazy_attach` синхронно: при зависшем
  peer без `'A'` poll-цикл демона может ждать до 500 мс вместо 100 мс —
  принятый компромисс ради нефлакичного `'E'`, проверяется тестом на поздний `'A'`.
- `deploy/native-osd/Makefile`: `wayland-scanner private-code/public-header` →
  `gcc ... $(pkg-config --cflags --libs wayland-client cairo freetype2)` →
  `deploy/native-osd/blood-overlay`.
- `PKGBUILD`: `makedepends=('base-devel' 'wayland')` (`wayland-scanner` --
  часть пакета `wayland`, отдельного пакета с таким именем в Arch нет;
  `wayland-protocols` не нужен при вендоренном XML);
  `depends` убрать `gtk4`, `gtk4-layer-shell`, `python-gobject`, добавить
  `wayland`, `cairo`, `freetype2`, `ttf-liberation`; `optdepends` и
  `post_install` поправить;
  `build()` сначала `make -C deploy/native-osd`, затем `blood check/lint/test`,
  затем `blood build` обоих бинарников; `package()` ставит
  `deploy/native-osd/blood-overlay` в
  `/usr/lib/blood-dictation/deploy/native-osd/blood-overlay`.
  `deploy/blood-dictation.service` не меняется (в пакете путь подменяется `sed`).
- `deploy/blood-overlay.py` **не удаляется** до явного согласия пользователя.
- **Бутстрап `_commit` (гейт на явную команду пользователя):** коммит и пуш
  выполняются **только после отдельного согласования** (`AGENTS.md`, правило
  «Без авто-коммитов и авто-пушей»). До этого проверку `makepkg -f` проводить
  на **временной копии PKGBUILD**, не трогая зафиксированный `_commit`:
  собрать архив из **рабочего дерева** (включая незакоммиченные файлы) с префиксом
  каталога, ожидаемым `build()`/`package()`:
  `tar --transform='s,^,blood-dictation-local/,' -czf /tmp/blood-dictation-local.tar.gz -T <(git ls-files -co --exclude-standard)`;
  во временном PKGBUILD выставить `_commit=local`, заменить только `source[0]`
  на `file:///tmp/blood-dictation-local.tar.gz` и пересчитать только
  `sha256sums[0]` (`source[1]`/`sha256sums[1]` с тулчейном Blood сохраняются) —
  тогда `cd "$srcdir/blood-dictation-$_commit"` совпадёт с
  корнем архива, а `git archive HEAD` (без незакоммиченных файлов и без префикса)
  не используется. После явного «коммит и пуш» зафиксировать
  новый `_commit` и sha256 архива `https://github.com/medellin17/blood-dictation/archive/<sha>.tar.gz`
  (по `PACKAGING.md:40-50`); проверка на старом `_commit=e9803db6...` собирает
  старую версию и невалидна.

**Как проверить?**
- `blood check && blood lint && blood test`: 69/69 старых (3 `UiBridge.Foot`
  проходят на `overlay_bin="true"` без нативного бинарника) + новые тесты
  `overlay_bin_path` для `/opt/blood/blood_dictation`,
  `/usr/lib/blood-dictation/blood_dictation`, `"./blood_dictation"` и тест
  `error()` после `close()` с `'E'`-кадром на локальном фикстуре.
- `makepkg -f` из `/tmp/blood-pkg` (с локальной подменой `source` до пуша,
  с обновлённым `_commit` после): `bsdtar -tf` содержит
  `usr/lib/blood-dictation/deploy/native-osd/blood-overlay`, `.PKGINFO` не
  требует GTK/Python.
- Имитация «без Omarchy»: временно переименовать
  `$XDG_RUNTIME_DIR/blood-dictation-osd.sock`, сделать toggle+cancel,
  убедиться, что OSD работает (обязательно вернуть сокет!).

### Карточка 4. Документация

Type: mechanical
Files: `ARCHITECTURE.md`, `OPERATIONS.md`, `README.md`, `PACKAGING.md`, `AGENTS.md`, `SYSTEM_INVARIANTS.md`, `docs/wire-contract.md`, `deploy/hyprland-bind.conf`, `CHANGELOG.md`, `INDEX.md`, `PKGBUILD` (строки `optdepends`/`post_install`)
Read: `docs/plan-native-osd.md`, `PKGBUILD`, `SYSTEM_INVARIANTS.md:25-26`

**Зачем?** Убрать doc-drift после смены fallback-рендера и зависимостей пакета.

**Что?** Обновить таблицы компонентов и владельцев состояния, команды сборки,
`depends` в инструкции установки, инвариант 9 (чеклист `ps` после сессии без
`blood-overlay`, не `blood-overlay.py`), `docs/wire-contract.md` §9.3 (обязательно
по `SYSTEM_INVARIANTS.md:25-26`: новый факт с источниками — C-рендер, бинарные
кадры, `zwlr_layer_shell_v1`, замер PSS), комментарий в
`deploy/hyprland-bind.conf:15`, записать замеры PSS до/после.

**Как проверить?** Сверка всех упоминаний `blood-overlay.py`, `gtk4`,
`gtk4-layer-shell`, `python-gobject`, `wayland-scanner` в активных доках,
`deploy/hyprland-bind.conf` и `PKGBUILD`: везде, кроме исторических записей
`CHANGELOG.md`, указан нативный `blood-overlay` и корректные пакеты Arch;
`docs/wire-contract.md` §9.3 содержит актуальный факт с источниками.

## Зависимости и деградация

- **Внутренние:** 2 ← 1 (каркас и замер PSS перед текстом), 3 ← 1 + 2, 4 ← 3.
- **Внешние:** `libwayland-client.so.0`, `libcairo.so.2`, `libfreetype.so.6`
  и кириллический TTF (`ttf-liberation`) в рантайме; `base-devel`, `wayland`
  (рантайм+`wayland-scanner`), `cairo`, `freetype2` (сборка);
  `wlr-layer-shell-unstable-v1.xml` v4 вендорится.
  - Нет `zwlr_layer_shell_v1` ≥4 или `wl_shm`: `blood-overlay` пишет
    диагностику в stderr → journal, выходит; демон видит обрыв attach,
    текст остаётся в буфере обмена (soft fail с диагностикой, не тихий).
  - Нет файла темы: Tokyo Night по умолчанию.
  - Нет системного шрифта (в обход пакета): показываем пилюлю без текста
    и пишем диагностику в stderr; на штатном Arch это исключено зависимостью
    `ttf-liberation`.
- **Откатываемость:** полная — реверт до `v0.1.1`; `deploy/blood-overlay.py`
  остаётся в дереве до отдельного согласования удаления.

## Предстартовая проверка

- **Сбой на проде:** рендер — отдельный процесс; падение не роняет демон,
  текст доставляется, причина видна в journal (stderr inherit).
- **Нагрузка ×10:** парсер бинарных кадров O(N) с жёстким лимитом, перерисовка
  ≤30 fps только во время сессии, 0 процессов в IDLE.
- **Параллельность:** одна сессия = один `blood-overlay`; новый spawn закрывает
  предыдущий fd.
- **Другие вызывающие:** резидентный Omarchy-плагин и `--tui` не затронуты.
- **Наблюдаемость:** stderr рендера в journal, `smaps_rollup` (PSS), `grim`,
  `hyprctl activewindow -j`, `/proc/<pid>/fd`.
- **Новый вектор атаки:** лимит на `len:u32le` и длину строки в парсере,
  никаких shell/eval, сокет 0600, без ключа и текста в логах рендера.
