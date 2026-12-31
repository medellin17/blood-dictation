# Changelog

## 2026-12-31 — мгновенная вставка превью при 1011 на стопе

- Причина инцидента 16:37–16:41 (большая диктовка 2 м 16 с): `1011 high
  demand` от Gemini пришёл на стопе до `turnComplete`; демон выбрасывал
  принятый interim-предпросмотр и переотправлял всё записанное аудио со
  скоростью 2.5× (~54 с) при закрытом OSD и пустом буфере, поэтому второй
  `CTRL+SPACE` выглядел как «вставил только со второго раза».
- `LiveTranscriber`: сохранение последнего принятого interim (`preview()`)
  после тех же фильтров отказов/не-речи; сброс на `start`/`restart`.
- `daemon_fallback_text`: на `FinalizeTimeout` и обрыве WS в `FINALIZING`
  вставляется `doc`, а при его отсутствии — последний `preview`.
  `daemon_replay_needed` не запускает PCM-реплей на стопе, если текст уже
  распознан; в `RECORDING` реплей сохранён. Повторная WS-проба после
  `Replay`/`Restart` убрана (двойной `event=replay` в журнале).
- `daemon_begin_replay`: если реплей всё же нужен, OSD переоткрывается в
  состоянии `FINALIZING` (спиннер «Расшифровка…») вместо тихого ожидания.
- Проверки: `blood check` ok, `blood lint` 7 advice, `blood test` 76/76,
  сборка `--release --opt z --lto full`, сервис перезапущен, живой
  toggle→cancel (`ready` 424 мс). Источник: journal 31.12 16:37:53–16:41:04,
  `docs/wire-contract.md` §9.9, `knowledge/bugs.md`.

## 2026-12-31 — v0.2.0: нативный OSD вместо Python/GTK4

- Вместо `python3 deploy/blood-overlay.py` (PSS ~47 МБ на сессию) работает
  нативный fallback `deploy/native-osd/blood-overlay` (C99, `libwayland-client`
  + `zwlr_layer_shell_v1` v4 + `wl_shm` + `cairo`/`freetype2`, ~52 КБ,
  PSS ~2–7 МБ; живой замер без Omarchy-сокета — 3.45 МБ).
  Канон вида — резидентный `Service.qml`; бинарный протокол кадров
  `S/I/D/E/L/C` и Omarchy-путь не изменились.
- `UiBridge`: `overlay_bin_path`, `UI_ATTACH_READ_MS` 100→500 мс,
  `UiBridge.error()` переоткрывает и fallback после `close()`; 3 теста
  `UiBridge.Foot` изолированы от файловой системы (`overlay_bin="true"`).
- Пустая расшифровка больше не показывает «Ошибка: пустая расшифровка»:
  `daemon_deliver_or_error` тихо вызывает `UiBridge.close()` и уходит в IDLE.
- `PKGBUILD`: убраны `gtk4`, `gtk4-layer-shell`, `python-gobject`; добавлены
  `wayland`, `cairo`, `freetype2`, `ttf-liberation`; `make -C deploy/native-osd`
  в `build()`. `makepkg` проверен с локальной подменой `source`.
- `make -C deploy/native-osd check` (парсер/UTF-8/tailText/тема),
  `blood check`, `lint`, `test` 71/71, живые скриншоты обоих путей OSD.

## 2026-12-30 — v0.1.1: плотная сборка (размер и RAM)

- Оба бинарника собираются с `--release --opt z --lto full` (PKGBUILD и локальные
  команды в доках): `blood_dictation` 2.19 → 1.24 МБ (−43%), `blood_tray`
  475 → 291 КБ (−39%), RSS/PSS демона 8.7/4.96 → 7.3/4.13 МБ (−16/−17%),
  `VmData` 38 → 11 МБ. Поведение и hot-path не меняются.
- `PKGBUILD`: `srcdir`/`pkgdir` перенесены в `.makepkg-src`/`.makepkg-pkg`,
  чтобы `makepkg` из корня репозитория не затирал `./src`.
- `blood check` ok, `blood lint` 7 advice, `blood test` 69/69, `makepkg` ok.

## 2026-12-30 — v0.1.0: авто-retry ConnectTimeout и Arch-пакет

- Один авто-retry при `таймаут подключения` на свежем сокете; TCP connect
  ограничен 3 с, TLS handshake — 5 с; прогрев warm после ошибки отложен на 60 с,
  чтобы залипший маршрут через `tun0` не блокировал приём `CTRL+SPACE`.
- Добавлены `PKGBUILD`, `PACKAGING.md`, раздел Arch-установки в `README.md`;
  пакет подходит для любого Arch + Hyprland (без Omarchy).

## 2026-12-29 — реплей записанного PCM при 1011 high demand

- Причина частых `1011` подтверждена из `reason=`: `This model is currently
  experiencing high demand...` (429/перегрузка `gemini-transcribe-live-1`).
- Демон локально буферизует PCM сессии (до 200 с / 6.4 МиБ) и при transient
  `1011` в `RECORDING`/`FINALIZING` один раз отправляет записанное аудио
  в свежую Live-сессию (`event=replay`, пайсинг 2.5×), затем вставляет
  финальный текст в исходное окно — повторять фразу не нужно.
- `blood check` ok, `blood lint` 7 advice, `blood test` 68/68, сборка ok;
  сервис перезапущен. Источник: `docs/plan-pcm-replay.md`, `src/main.blood`,
  `src/daemon.blood`, `src/main_tests.blood`, `src/daemon_tests.blood`.

## 2026-12-29 — страховка текста при обрыве WS на финализации

- При закрытии WS сервером (например, `1011` до `turnComplete`) в
  `FINALIZING` вставляется последний `inputTranscription`, как при
  `FinalizeTimeout`; без текста — error-путь без вставки.
- `event=error` дописывает санитизированный `reason=`; `UiBridge.error()`
  переоткрывает резидентный OSD после `close()` на stop, чтобы ошибка была
  видна, а не терялась из-за `dead=true`.
- `blood check` ok, `blood lint` 7 advice, `blood test` 66/66, сборка ok;
  сервис перезапущен. Источник: `src/daemon.blood`, `src/main.blood`,
  `src/uibridge.blood`, `src/daemon_tests.blood`, journal 17:57:43–17:58:11.

## 2026-12-27 — вставка в окно, где нажат стоп

- Целевое окно перезахватывается на повторном CTRL+SPACE в `RECORDING`: если
  переключиться в другое окно во время диктовки, текст вставляется в текущее
  окно, а не возвращает фокус в окно старта. Захват на старте (`IDLE`)
  сохранён; автостоп (`LimitReached`) — без изменений. `blood check` ok,
  `blood lint` 7 advice, `blood test` 59/59, сборка ok; сервис перезапущен.
- Источник: `src/daemon.blood`, `src/daemon_tests.blood`,
  `docs/wire-contract.md` §9.4.

## 2026-12-27 — резидентный OSD в Omarchy shell вместо Python/GTK4

- Добавлен плагин `deploy/omarchy-plugin/blood-dictation/` (Quickshell,
  `medellin17.blood-dictation`): `SocketServer` на
  `$XDG_RUNTIME_DIR/blood-dictation-osd.sock` + маленький `PanelWindow` по
  размеру карточки (184/216/392px, низ по центру, overlay, keyboard none):
  точка/спиннер, волна по RMS, таймер, ✕-отмена, текущая фраза/ошибка.
- `UiBridge.spawn` сначала подключается к резидентному сокету и шлёт кадры
  hex-строками (протокол общий с legacy TUI), fallback — прежний
  `deploy/blood-overlay.py`. Тесты UiBridge изолированы
  (`ui_foot_state_new_local`), `blood test` 58/58.
- Живой null-sink: отдельных процессов оверлея нет, `omarchy-shell` +4.1 МБ PSS
  на время показа и ~0 после скрытия (вместо процесса ~47 МБ на сессию);
  плагин слинкован в `~/.config/omarchy/plugins/medellin17.blood-dictation` и
  включён в `shell.json`. Трей: SNI Category исправлен на `ApplicationStatus`.
- Проверки: корень `check` ok / `lint` 0 warning / `test` 58/58 / build;
  `tray` `check` ok / `lint` 0 warning / `test` 4/4 / build.
- Исправление OSD (2026-12-27): длинный interim-текст «застывал» на первых
  4 строках (`maximumLineCount`/`elide` не скроллили вниз). Теперь плагин
  показывает хвост последних ~110 символов (последняя фраза с кареткой),
  проверено инъекцией длинного текста в сокет + `grim`: виден `КОНЕЦ-ХВОСТ`.

## 2026-12-27 — тёплый транспорт + трей на Blood

- Трей переписан на Blood: `tray/` (отдельный пакет, бинарник `blood_tray`)
  реализует D-Bus wire-кодек (SASL EXTERNAL, Hello, RequestName, AddMatch,
  method call/return, Properties, Introspectable) поверх `std.sys.Unix` и
  StatusNotifierItem + dbusmenu; юнит `blood-dictation-tray.service` запускает
  `blood_tray`. Память: RSS 28.5 → 2.4 МиБ, PSS 15.8 → ~2 МиБ; 1 поток, CPU ~0.
  `deploy/blood-tray.py` оставлен как legacy (юнитом не используется).
- Скорость старта: тёплое TCP/TLS-предподключение в IDLE (`src/main.blood`,
  `Option<http.Socket>`, probe 0.2 мс, refresh после сессии и раз в 30 с,
  fallback на `daemon_establish`). Живой null-sink: `perf stage=transport
  warm=true dt_ms=0`, `hotkey→Ready` 313–513 мс (было p50 ~548 мс, из них
  ~240 мс TLS); `blood check` ok, `blood test` 58/58, `tray` 4/4, сборка ok.
- Документация: ARCHITECTURE, OPERATIONS, SYSTEM_INVARIANTS (#10), SPEC §4,
  docs/perf-baseline §7, docs/perf-plan.

## 2026-12-27 — миграция Blood v0.0.23 → v0.0.25

- Тулчейн `0.0.25` установлен рядом с `0.0.23`; на время миграции глобальный
  `~/.blood/default` не менялся. После приёмки ветка влита в `master`,
  `~/.blood/default` переключён на `0.0.25`, тулчейн `0.0.23` удалён.
- Пин проекта: `toolchain: "0.0.25"` в `package.blood`; `blood pkg update`
  перевёл `http`/`tui`/`audio` (и транзитивные пакеты) на тег `v0.0.25`
  в `package.lock` (commit `427981f4`).
- `blood rewrite --to 0.0.24 --from 0.0.23 --apply --allow-dirty`: 0 файлов
  изменено, 43 заметки (ложные срабатывания на методах `close`/`send`/`clear`;
  `http.Pool` в коде нет). Правила `0.0.25` — 0 изменений. Ручных правок
  кода, протокола и поведения не потребовалось.
- Проверки: `blood check` ok, `blood lint` exit 0 (7 advice, 0 warning),
  `blood test` 58/58 passed, `blood build -o blood_dictation` ok.
- Живой null-sink прогон: OSD (карточка, текст, волна, таймер), вставка в
  GTK4-приёмник, буфер `wl-paste`, отмена `--cancel` без вставки/изменения
  буфера. Перф: `toggle_handle 13 мс`, `est_tls 215 мс`,
  `hotkey→Ready 543 мс`, `stop→paste 34 мс` — в пределах ориентира v0.0.23.
  Default source восстановлен, null-sink выгружен, зависших процессов нет.

## 2026-12-27 — OSD-оверлей в стиле Handy (GTK4 layer-shell)

- Живой OSD заменён с `foot`-терминала на нативный оверлей
  `deploy/blood-overlay.py` (GTK4 + gtk4-layer-shell + cairo, слой overlay,
  снизу по центру, keyboard_mode none — фокус не забирает).
- Вид как у Handy, цвета — наши (из темы Omarchy `colors.toml`): скруглённая
  карточка-пилюля; строка 40px: пульсирующая точка, 9-столбиковая волна по
  реальному RMS микрофона (`pcm_level_rms` → кадр `'L'`), таймер, ✕.
  Раскрытие в панель 392px с текущей фразой курсивом (кап 64px), мигающая
  каретка; компактная пилюля 184px (216px в работе «Расшифровка…»).
  Ошибка — карточка-уведомление красным текстом.
- Протокол OSD: новый кадр `'L'` (RMS 0..255, 2 байта); `UiBridge.level`;
  парсер в `ui.blood` (legacy `--tui`/тесты) и в оверлее.
- Крестик ✕ работает: клик (с hover-подсветкой) шлёт `CANCEL_BYTE 0x02` в
  основной сокет → новый `DaemonEvent.Cancel` → тихая отмена из CONNECTING /
  RECORDING / FINALIZING в IDLE без вставки/ошибки, OSD закрывается.
  Добавлен CLI `blood_dictation --cancel`.
- Legacy-рендер `ui.blood` / `foot --tui` оставлен для отладки и тестов.
- Тесты: `58/58` (level-RMS, пути к скрипту оверлея, кадр `'L'`, отмена в
  таблице переходов и handle-тесты отмены в RECORDING/FINALIZING).

## 2026-12-27 — скорость, стабильность, буфер обмена

- TUI больше не блокирует старт: `UiBridge.spawn` без ожидания attach;
  `tick`/`state` дают снапшот и обновление состояния сразу; OSD закрывается
  мгновенно на стоп/отмену.
- Микрофон открывается первым (до `hyprctl`/TUI/сети); `POLL_SLICE_MS` 5 мс,
  `WS_PROBE_WAIT_NS` 2 мс; `FocusGuard.restore` без лишнего `hyprctl eval`;
  пауза 8 мс между `wl-paste`-попытками.
- Доставка: текст всегда копируется в буфер (`Sink.copy`), в т.ч. без целевого
  окна; `wtype -m ctrl`; `wtype -M ctrl v -m ctrl`.
- Фильтры: `live_is_assistant_refusal` расширен; `live_is_non_speech` отсекает
  эмодзи/знаки без букв (`👁`, `👀`).
- Исправлен вечный busy-loop reap (`waitpid(-1, WNOHANG)` вместо
  `wait_no_reap`), зомби `foot` пожинаются.
- Трей: retry регистрации у StatusNotifierWatcher и перерегистрация при
  рестарте вотчера.
- Перф-метки `perf stage=...` и обновление документации (README, ARCHITECTURE,
  OPERATIONS, INDEX, ADR, knowledge, perf-доки).
