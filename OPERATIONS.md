---
confidence: high
status: active
last_verified: 2026-12-27
---

# Операции: сборка, запуск, диагностика

## Сборка и проверки

```bash
export PATH="$HOME/.blood/bin:$PATH"
cd /mnt/disk-e/vibecoding/Projects/blood-dictation
make -C deploy/native-osd && make -C deploy/native-osd check
blood check && blood lint && blood test && blood build --release --opt z --lto full -o blood_dictation
(cd tray && blood check && blood test && blood build --release --opt z --lto full -o ../blood_tray)
```

Ожидаемо: `check` ок, `lint` exit 0 (7 принятых advice), `test` 71/71 passed,
`build` создаёт `blood_dictation` (исключён в `.gitignore`). Blood — `v0.0.25`
(пин `toolchain: "0.0.25"` в `package.blood`; глобальный `~/.blood/default`
тоже `v0.0.25`, тулчейн `0.0.23` удалён), зависимости `http`, `tui`, `audio`
из `package.lock` на теге `v0.0.25`.

## Установка/обновление сервисов

```bash
cp deploy/blood-dictation.service deploy/blood-dictation-tray.service ~/.config/systemd/user/
# ~/.config/systemd/user/blood-dictation.env (chmod 600): GEMINI_API_KEY=...
systemctl --user daemon-reload
systemctl --user enable --now blood-dictation blood-dictation-tray
systemctl --user restart blood-dictation blood-dictation-tray   # после пересборки
```

- `blood-dictation.service`: `ExecStart=.../blood_dictation daemon`,
  `EnvironmentFile=%h/.config/systemd/user/blood-dictation.env`,
  `After=graphical-session.target`.
- `blood-dictation-tray.service`: `blood_tray` (Blood; `tray/`, свой D-Bus
  кодек, без Python/GLib; ~2.5 МиБ RSS). Трей ждёт появления
  `StatusNotifierWatcher` (retry каждые 2 с) и перерегистрируется при его
  рестарте. `deploy/blood-tray.py` — legacy, юнитом не используется.
- Хоткей: `~/.config/hypr/bindings.lua` →
  `o.rebind("CTRL + SPACE", "Blood dictation", ".../blood_dictation --toggle")`.
- OSD — резидентный плагин Omarchy shell (Quickshell): симлинк
  `~/.config/omarchy/plugins/medellin17.blood-dictation -> <repo>/deploy/omarchy-plugin/blood-dictation`
  и id `medellin17.blood-dictation` в `~/.config/omarchy/shell.json` → `"plugins"`
  (hot-reload). Демон подключается к его сокету
  `$XDG_RUNTIME_DIR/blood-dictation-osd.sock`; fallback — прежний
  `<repo>/deploy/native-osd/blood-overlay <sock>` (C99 + Wayland layer-shell v4, `BLOOD_OSD_DEBUG=1` для диагностики кадров без текста, только
  если плагин недоступен): слой `overlay`, namespace
  `blood-dictation-overlay`, снизу по центру, отступ 67 px,
  `keyboard_mode = none` (фокус не забирает). Правило Hyprland не требуется
  (старое правило `blood-dictation-tui` в `~/.config/hypr/hyprland.lua`
  относится к legacy `foot --tui`).
  Вид по мотивам Handy: скруглённая карточка (фон/текст/акцент/рамка берутся
  из `~/.local/state/omarchy/current/theme/colors.toml`), компактная пилюля
  184px (216px в работе), раскрытая панель 392px: сверху — только текущая
  фраза курсивом (кап 64px, мигающая каретка), снизу — строка 40px:
  точка-акцент (пульс), волна из 9 столбиков по реальному RMS микрофона,
  таймер и ✕ (в shell-плагине — `PanelWindow` по размеру карточки, без
  отдельного процесса; +~4 МБ PSS `omarchy-shell` на время показа).
  Fallback требует `wayland`, `cairo`, `freetype2`, `ttf-liberation`; процесс живёт
  только во время сессии (PSS ~2–7 МБ вместо ~47 МБ у прежнего GTK4). Клик по ✕ (с hover-подсветкой) отменяет диктовку: шлёт
  `0x02` в основной сокет → `DaemonEvent.Cancel` → тихо IDLE, без вставки и
  без ошибки, OSD закрывается; то же из CLI — `blood_dictation --cancel`.

## Штатная работа

- `CTRL+SPACE` — старт; повторный `CTRL+SPACE` — стоп и вставка в исходное окно.
- Текст всегда остаётся в буфере обмена (`wl-copy --sensitive`); без целевого
  окна — только копируется в буфер.
- OSD появляется после attach оверлея (снапшот состояния), волна реагирует
  на голос (кадры `'L'`), текст обновляется по мере ответов сервера; на стоп
  окно закрывается сразу, процесс оверлея выходит.

## Диагностика

```bash
systemctl --user is-active blood-dictation blood-dictation-tray
systemctl --user status blood-dictation --no-pager
journalctl --user -u blood-dictation --no-pager -n 80
journalctl --user -u blood-dictation-tray --no-pager -n 30
ps -eo pid,rss,stat,comm,args | grep -E 'blood_dictation|blood_tray|blood-overlay|foot|wl-copy'
ls -la /run/user/1000/blood-dictation-osd.sock   # сокет резидентного OSD-плагина
```

Полезные строки журнала (без ключа и текста):
- `perf stage=toggle_handle|est_dns|est_trust|est_tcp|est_tls|establish|upgrade_sent|ready|first_interim|deliver_*|final` — тайминги, мс.
- `deliver clipboard_owned=true|false`, `deliver focus_restored=...`, `deliver paste_sent`.
- `event=ready|interim|final|error <сообщение>`, `event=replay trigger=1011
  captured=<байт>`, `session end ... dropped=... mic_chunks=...`.

Типовые проблемы:
- **`таймаут подключения`** — Gemini не прислал `setupComplete` за 10 с (`CONNECT_TIMEOUT_S`). Один авто-retry поднимает свежий транспорт (`event=retry trigger=connect_timeout attempt=1`); при повторном таймауте сессия терминальна. Установка транспорта ограничена TCP connect 3 с + TLS handshake 5 с, а прогрев warm после ошибки отложен на 60 с, чтобы залипший маршрут через `tun0` не блокировал приём повторного `CTRL+SPACE`.
- **`WebSocket закрыт кодом 1011`** — сервер Gemini закрыл сессию (internal
  error / лимит, `429/5xx`), не наш транспорт; в журнале пишется
  санитизированный `reason=...` (типично `This model is currently experiencing
  high demand...`). В `CONNECTING` — один авто-retry на свежем сокете; в
  `RECORDING`/`FINALIZING` при непустом локальном буфере PCM (`event=replay`)
  записанное аудио один раз отправляется в новую сессию, чтобы не повторять
  фразу. На стопе (`FINALIZING`) при уже распознанном тексте реплей не
  запускается; если реплей всё же идёт, OSD показывает «Расшифровка…».
  При обрыве до финала вставляется `inputTranscription` либо принятый
  interim-предпросмотр (`daemon_fallback_text`), как при таймауте финализации;
  без текста — error-путь.
  При частых `high demand` проверьте тариф/квоту `gemini-transcribe-live-1`.
- **`StatusNotifierWatcher не найден`** — устаревший/ранний старт трея; текущая
  версия повторяет регистрацию. Проверка:
  `gdbus call --session --dest org.kde.StatusNotifierWatcher --object-path /StatusNotifierWatcher --method org.freedesktop.DBus.Properties.Get org.kde.StatusNotifierWatcher RegisteredStatusNotifierItems`
  — должно быть `org.blood.Dictation/org/blood/Dictation`.
- **Пробел «не работает»** — проверить залипший Ctrl после `wtype` (в текущей
  версии доставка делает `-m ctrl`): `wtype -m ctrl`.
- **Демон не останавливается, `--toggle` висят** — исторический баг
  `wait_no_reap` (WNOWAIT) в reap-цикле; исправлено на `waitpid(-1, WNOHANG)`.
  Если повторится: `pkill -9 -x blood_dictation`, `systemctl --user reset-failed blood-dictation`,
  `systemctl --user start blood-dictation`.
- **Копировать перф**: `journalctl --user -u blood-dictation | grep 'perf stage='`.

## Тестовый микрофон-риг (null sink)

Меняет default source; ОБЯЗАТЕЛЬНО вернуть исходный:

```bash
pactl load-module module-null-sink sink_name=blood_probe
pactl set-default-source blood_probe.monitor
paplay --device=blood_probe /tmp/opencode/blood-smoke/phrase10s.wav   # 16 kHz s16le mono
# ... прогон диктовки ...
# ОБЯЗАТЕЛЬНО вернуть:
pactl set-default-source alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback
pactl unload-module module-null-sink
```

Не запускать живые сессии на реальном микрофоне в тишине для тестов: шум может
дать ассистентскую вставку. Для проверки горячего пути используйте null sink и
целевое окно-приёмник; после любых экспериментов возвращайте default source.

## Безопасность

- `GEMINI_API_KEY` — только из `~/.config/systemd/user/blood-dictation.env`
  (0600). Не логировать/не цитировать; строка `key=` в логах запрещена;
  ошибки рендерятся `daemon_error_message` / `map_error` без URL и ключа.
- Транскрипт и содержимое буфера в журнал не пишутся.
