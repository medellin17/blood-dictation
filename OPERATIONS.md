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
blood check && blood lint && blood test && blood build -o blood_dictation
```

Ожидаемо: `check` ок, `lint` exit 0 (7 принятых advice), `test` 52/52 passed,
`build` создаёт `blood_dictation` (исключён в `.gitignore`). Blood — `v0.0.23`,
зависимости `http`, `tui`, `audio` из `package.lock`.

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
- `blood-dictation-tray.service`: `python3 deploy/blood-tray.py` (python-dbus +
  GLib). Трей теперь сам ждёт появления `StatusNotifierWatcher` (retry каждые 2 с)
  и перерегистрируется при его рестарте.
- Хоткей: `~/.config/hypr/bindings.lua` →
  `o.rebind("CTRL + SPACE", "Blood dictation", ".../blood_dictation --toggle")`.
- OSD: `~/.config/hypr/hyprland.lua` правило для окна class
  `blood-dictation-tui`: `no_focus`, `no_initial_focus`, `float`, `1000x200`,
  позиция `780 1173`.

## Штатная работа

- `CTRL+SPACE` — старт; повторный `CTRL+SPACE` — стоп и вставка в исходное окно.
- Текст всегда остаётся в буфере обмена (`wl-copy --sensitive`); без целевого
  окна — только копируется в буфер.
- OSD появляется сразу после подключения `foot` (снапшот состояния), текст
  обновляется по мере ответов сервера; на стоп окно закрывается сразу.

## Диагностика

```bash
systemctl --user is-active blood-dictation blood-dictation-tray
systemctl --user status blood-dictation --no-pager
journalctl --user -u blood-dictation --no-pager -n 80
journalctl --user -u blood-dictation-tray --no-pager -n 30
ps -eo pid,stat,comm,args | grep -E 'blood_dictation|foot|wl-copy'
```

Полезные строки журнала (без ключа и текста):
- `perf stage=toggle_handle|est_dns|est_trust|est_tcp|est_tls|establish|upgrade_sent|ready|first_interim|deliver_*|final` — тайминги, мс.
- `deliver clipboard_owned=true|false`, `deliver focus_restored=...`, `deliver paste_sent`.
- `event=ready|interim|final|error <сообщение>`, `session end ... dropped=... mic_chunks=...`.

Типовые проблемы:
- **`WebSocket закрыт кодом 1011`** — сервер Gemini закрыл сессию (internal
  error), не наш транспорт; демон возвращается в IDLE. Если повторяется —
  зафиксировать время и смотреть журнал; авторетрая пока нет.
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
