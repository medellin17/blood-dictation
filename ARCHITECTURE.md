---
confidence: high
status: active
last_verified: 2026-12-27
---

# Архитектура Blood dictation

## Обзор

Один резидентный процесс `blood_dictation daemon` владеет всем состоянием
сессии и внешними ресурсами (ALSA, Unix-сокет, WS-транспорт, TUI-сокет).
Режимы входа (`src/main.blood`): `daemon` (по умолчанию), `--toggle` (stateless
клиент: 1 байт `0x01` в сокет → 1 байт состояния), `--tui <sock>` (отдельный
процесс в `foot`).

Поток одной диктовки:

```
CTRL+SPACE → --toggle → Unix-сокет → Daemon.handle(.Toggle)
  ├─ MicSource.open (ALSA, первым — пре-ролл копится сразу)
  ├─ FocusGuard.capture_target (hyprctl activewindow -j)
  ├─ UiBridge.spawn (foot, БЕЗ ожидания attach; attach ленивый по tick)
  └─ LiveTranscriber.start (сборка upgrade-запроса)
→ daemon_session: blocking daemon_establish (DNS→TCP→TLS) → upgrade →
  poll-цикл: ALSA fd + toggle-сокет + сигналы; WS-probe; TX; таймеры
→ Ready (setupComplete) → Recording → activityStart → pre-roll → PCM 3200 B
→ повторный CTRL+SPACE → Finalizing (activityEnd, мик. закрыт, OSD закрыт сразу)
→ Final → Sink.deliver (wl-copy → проверка → focus → wtype Ctrl+V) → Idle
```

## Компоненты и границы (seam'ы)

| Модуль | Ответственность | Seam / подмена |
|---|---|---|
| `src/main.blood` | entry, внешний poll-цикл демона, `daemon_serve_toggle`, `daemon_session`, `daemon_establish` (блокирующий DNS→TCP→TLS), perf-логи, reap детей | — |
| `src/daemon.blood` | `DaemonState` (Idle/Connecting/Recording/Finalizing), чистая таблица `daemon_next`, typed-ошибки, эффекты `daemon_handle` | `UiBridge`, `FocusGuard`, `Sink`, `PcmDevice` |
| `src/live.blood` + `src/contract.blood` | sans-I/O `LiveTranscriber`: протокол setup→Ready→activityStart→PCM→activityEnd→Final, `ChunkQueue`, гейт TX 64 КБ, фильтры `live_is_assistant_refusal` / `live_is_non_speech` | без сети/часов (кроме Random для масок) |
| `src/mic.blood` + `src/alsa.blood` | `MicSource`, `ChunkQueue`, ALSA FFI (`libasound.so.2`), `snd_pcm_start` обязателен | `PcmDevice.Alsa` / фикстура в тестах |
| `src/focus.blood` | `capture_target`, `restore` через `hyprctl`, подтверждение ≤300 мс | `FocusGuard.Hyprland` |
| `src/deliver.blood` | `copy(text)` и `deliver(text, addr)`: `wl-copy` → проверка владения → фокус → `wtype -M ctrl v -m ctrl` | `Sink.Real` |
| `src/uibridge.blood` | per-daemon Unix-сокет TUI, кадры `S/I/D/E/C` (`A` — attach), снапшот, очередь до attach (32, drop-oldest), `tick`/`state`, dwell ошибки | `UiBridge.Foot` / `None` |
| `src/ui.blood` | процесс TUI: connect, `A`, парсер потока кадров, санитизация, рендер ≤10 Гц, poll 10 мс | `ui_built` через `pkg/tui` |
| `deploy/blood-tray.py` | SNI-иконка + меню «Выйти из приложения» (python-dbus/GLib) | отдельный systemd-сервис |

`deploy/blood-dictation.service` и `deploy/blood-dictation-tray.service` —
раздельные user-юниты; ключ только из `EnvironmentFile`.

## Владельцы состояния

| Состояние | Владелец | Примечание |
|---|---|---|
| Фаза сессии, целевое окно, дедлайн CONNECTING, буфер текста | `Daemon` (`src/daemon.blood`) | единственный писатель; `--toggle` stateless |
| Протокол Live-сессии (`phase`, `doc`, очередь, `tx`) | `LiveTranscriber` | управляется из poll-цикла демона |
| Устройство микрофона | `MicSource` | открывается в `.Toggle`, закрывается на stop/ошибке |
| TUI-соединение, очередь кадров | `UiFootState` под `Mutex` | `tick`/`state`/`interim`/`document`/`error`/`close` |
| Буфер обмена | `wl-copy --sensitive` (отделённый потомок) | живёт, пока не перезапишут/не остановят сервис |
| Сокет демона | `$XDG_RUNTIME_DIR/blood-dictation.sock` (0600) | stale unlink перед bind, unlink на выходе |
| TUI-сокет | `$XDG_RUNTIME_DIR/blood-dictation-tui-<pid>` (0600) | stale unlink на spawn |

## Ключевые архитектурные решения

- **ALSA FFI + raw WebSocket вместо Python-стека** — см.
  [docs/adr/0001-alsa-and-raw-ws.md](docs/adr/0001-alsa-and-raw-ws.md).
- **Один poll-цикл в демоне:** ALSA fd, toggle-сокет и signalfd — в общем
  `std.sys.Poller`; WS-fd недоступен (внутри `http.Socket`), поэтому чтение —
  probe с коротким дедлайном (`WS_PROBE_WAIT_NS = 2 мс`) раз в слайс
  (`POLL_SLICE_MS = 5 мс`). TX пишется после probe.
- **TUI не на hot-path:** `UiBridge.spawn` только запускает `foot` и отдаёт
  `Detached`; attach принимается лениво из poll-цикла (`tick`), кадры до attach
  копятся в ограниченной очереди. На stop/отмене TUI закрывается сразу.
- **Доставка синхронна в конце сессии:** суммарно ~33 мс типично; при пустом
  финале/отказе/не-речи не вставляем; без целевого окна — только `copy` в буфер.
- **Ошибки типизированы** (`DaemonError`, `LiveError`, `MicError`) и рендерятся
  без URL/ключа (`daemon_error_message`, `map_error`).

## Известные ограничения и точки пересмотра

- `daemon_establish` блокирует poll-цикл на DNS→TCP→TLS (~200–400 мс по
  замерам); в это окно toggle/ALSA не обслуживаются. Кандидат — неблокирующий
  handshake в общем poll-цикле и/или предподключение (P2 в
  [docs/perf-plan.md](docs/perf-plan.md)).
- `SMART` — режим по умолчанию (SPEC): возможны переписывание текста и
  ассистентские вставки на шум; смягчено фильтрами, радикально — переход на
  `VERBATIM` по решению пользователя.
- TUI запускается на каждую сессию (холодный `foot`); тёплое окно требует
  отдельного решения (RAM/CPU vs скорость).
- `wl-copy` принадлежит cgroup `blood-dictation.service`: остановка/рестарт
  сервиса очищает текущий буфер обмена.
- Перф-факты и статусы — [docs/perf-baseline.md](docs/perf-baseline.md);
  исторические баги — [knowledge/bugs.md](knowledge/bugs.md).
