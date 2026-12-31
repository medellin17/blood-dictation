# AGENTS.md — Blood voice dictation

Документация проекта: [INDEX.md](INDEX.md) (карта доков),
[README.md](README.md), [ARCHITECTURE.md](ARCHITECTURE.md),
[OPERATIONS.md](OPERATIONS.md), [SYSTEM_INVARIANTS.md](SYSTEM_INVARIANTS.md),
[docs/wire-contract.md](docs/wire-contract.md) (факты с источниками),
[docs/perf-baseline.md](docs/perf-baseline.md), [docs/perf-plan.md](docs/perf-plan.md),
[docs/handoff.md](docs/handoff.md) (бриф для чистой сессии).
Не редактировать `SPEC.md` и `PLAN.md` без явной команды.

## Стек и команды

Blood `v0.0.25` (пин `toolchain: "0.0.25"` в `package.blood`; глобальный
`~/.blood/default` также `v0.0.25`, тулчейн `0.0.23` удалён),
`export PATH="$HOME/.blood/bin:$PATH"`, все команды из корня проекта.
Зависимости: `http`, `tui`, `audio`; временные файлы — `/tmp/opencode`.
Git-репозиторий (ветка `master`); `blood_dictation` и `*.env` исключены в `.gitignore`.
Commit/push — только по явной команде пользователя.

```bash
make -C deploy/native-osd && make -C deploy/native-osd check
blood check && blood lint && blood test && blood build --release --opt z --lto full -o blood_dictation
systemctl --user is-active blood-dictation blood-dictation-tray
journalctl --user -u blood-dictation --no-pager
```

`blood lint` выходит 0 при 7 принятых advice; `blood test` — 76/76 passed.

## Состав

- `src/main.blood` — entry (`daemon` / `--toggle` / `--cancel` / `--tui`), poll-цикл сессии,
  `daemon_establish()` (блокирующий DNS→TCP→TLS).
- `src/daemon.blood` — состояния, таблица переходов, typed-ошибки, эффекты.
- `src/live.blood`, `src/contract.blood` — sans-I/O LiveTranscriber,
  raw `BidiGenerateContent` (SMART, PCM 16 kHz s16le mono, 3200 B/100 мс).
- `src/mic.blood`, `src/alsa.blood` — ALSA FFI (`snd_pcm_start` обязателен).
- `src/focus.blood`, `src/deliver.blood` — Hyprland focus + `wl-copy`/`wtype`.
- `src/uibridge.blood` — сокет OSD (кадры `S/I/D/E/L/C`), `level` (RMS);
  сначала подключается к резидентному OSD Omarchy shell
  (`$XDG_RUNTIME_DIR/blood-dictation-osd.sock`, кадры hex-строкой на строку),
  иначе fallback на нативный `deploy/native-osd/blood-overlay`.
- `deploy/omarchy-plugin/blood-dictation/` — резидентный OSD-плагин Omarchy
  shell (Quickshell: `SocketServer` + маленький `PanelWindow` по размеру
  карточки); на этой машине слинкован в
  `~/.config/omarchy/plugins/medellin17.blood-dictation` и включён в
  `~/.config/omarchy/shell.json`. `deploy/native-osd/` — нативный fallback OSD
  (GTK4 + layer-shell); `src/ui.blood` — legacy TUI (`--tui`) и парсер кадров.
- `tray/` — трей на Blood (`tray/src/main.blood`, `tray/src/dbus.blood` — свой
  минимальный D-Bus wire-кодек; сборка `cd tray && blood build --release --opt z --lto full -o ../blood_tray`,
  тесты 4/4); `deploy/blood-dictation-tray.service` запускает `blood_tray`.
  `deploy/blood-tray.py` — legacy python-dbus helper (не используется).
- `deploy/native-osd/` — нативный fallback OSD (C99, `libwayland-client` +
  `zwlr_layer_shell_v1` v4 + `wl_shm` + `cairo`/`freetype2`, ~52 КБ).
- `deploy/` — systemd-юниты демона и трея; legacy `blood-overlay.py` не используется.

## Правила проекта

- `GEMINI_API_KEY` только из `~/.config/systemd/user/blood-dictation.env`
  (0600); не логировать, не цитировать, `key=` в логах запрещён.
- Хоткей CTRL+SPACE (`~/.config/hypr/bindings.lua:96`); SUPER+SPACE —
  Omarchy menu. OSD — резидентный плагин Omarchy shell
  (`deploy/omarchy-plugin/blood-dictation`, Quickshell `SocketServer` +
  `PanelWindow` по размеру карточки, без фокуса, правило Hyprland не нужно);
  fallback — `deploy/native-osd/blood-overlay` (нативный layer-shell v4). `hyprland.lua`-правило
  для `blood-dictation-tui` относится только к legacy `foot --tui`.
  Hyprland 0.56 Lua: фокус только через
  `hl.dispatch(hl.dsp.focus({window='address:...'}))`.
- Тестовый микрофон-риг (null sink) обязательно восстанавливает
  `pactl set-default-source alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback`.
- `Project-Systems/satella2` — read-only референс; `vibecoding-memory` и
  `satella2-memory` не трогать.
- Статусы: `ПОДТВЕРЖДЕНО` / `ГИПОТЕЗА` / `ОПРОВЕРГНУТО`; каждый факт в
  `docs/wire-contract.md` — с источником.

## Текущий фокус

Карточки 1–4 закрыты, Карточка 5 (README/ARCHITECTURE/ADR/индекс) заведена
2026-12-27. Оптимизация скорости P0–P1 выполнена (замеры — `docs/perf-baseline.md`
§5; остаток — `docs/perf-plan.md`, P2: неблокирующий TLS-handshake/предподключение).
Живые тесты — только null-sink с возвратом default source; не гонять реальный
микрофон в тишине (ассистентские вставки). Новую задачу начинать только после
явного «давай» пользователя; полный бриф — `docs/handoff.md`.
