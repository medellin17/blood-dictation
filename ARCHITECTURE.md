---
confidence: high
status: active
last_verified: 2026-12-27
---

# Архитектура Blood dictation

## Обзор

Один резидентный процесс `blood_dictation daemon` владеет всем состоянием
сессии и внешними ресурсами (ALSA, Unix-сокет, WS-транспорт, сокет OSD).
Режимы входа (`src/main.blood`): `daemon` (по умолчанию), `--toggle` (stateless
клиент: 1 байт `0x01` в сокет → 1 байт состояния), `--tui <sock>` (legacy
терминальный рендер в `foot`; живой OSD — резидентный плагин Omarchy shell
`deploy/omarchy-plugin/blood-dictation`, fallback — нативный
   `deploy/native-osd/blood-overlay`).

Поток одной диктовки:

```
CTRL+SPACE → --toggle → Unix-сокет → Daemon.handle(.Toggle)
  ├─ MicSource.open (ALSA, первым — пре-ролл копится сразу)
  ├─ FocusGuard.capture_target (hyprctl activewindow -j)
  ├─ UiBridge.spawn (подключение к резидентному OSD Omarchy shell на
  │   $XDG_RUNTIME_DIR/blood-dictation-osd.sock; fallback —
  │   deploy/native-osd/blood-overlay с ленивым attach по tick)
  └─ LiveTranscriber.start (сборка upgrade-запроса)
→ daemon: тёплый транспорт (TCP+TLS установлен в IDLE, probe 0.2 мс;
  после сессии прогрев отложен на 300 мс) → upgrade →
  (Toggle в CONNECTING перезапускает попытку на свежем сокете, сохраняя
  пре-ролл; transient-ошибка CONNECTING → 1 авто-retry на свежем сокете) →
  poll-цикл: ALSA fd + toggle-сокет + сигналы; WS-probe; TX; таймеры;
  после каждого PCM-куска — UiBridge.level(RMS 0..255)
→ Ready (setupComplete) → Recording → activityStart → pre-roll → PCM 3200 B
→ повторный CTRL+SPACE → Finalizing (перезахват target — текущее окно,
  activityEnd, мик. закрыт, OSD закрыт сразу)
→ Final (или обрыв WS до turnComplete → `daemon_fallback_text`:
   inputTranscription, иначе последний interim-предпросмотр)
  → Sink.deliver (wl-copy → проверка → focus → wtype Ctrl+V) → Idle
  └─ transient 1011 + записанный PCM без распознанного текста → Replay:
     OSD «Расшифровка…», свежая Live-сессия, реплей сохранённых кусков
     → activityEnd → Final → Sink.deliver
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
| `src/uibridge.blood` | per-daemon Unix-сокет OSD, кадры `S/I/D/E/L/C` (`A` — attach), снапшот, очередь до attach (32, drop-oldest), `tick`/`state`/`level`, dwell ошибки | `UiBridge.Foot` / `None` |
| `deploy/omarchy-plugin/blood-dictation` | Резидентный OSD в Omarchy shell (Quickshell): `SocketServer` на `$XDG_RUNTIME_DIR/blood-dictation-osd.sock`, парсер hex-кадров, маленький `PanelWindow` (слой overlay, низ по центру, keyboard none) по размеру карточки 184/216/392×40(+текст до 64px), волна по `'L'`, таймер, каретка, ✕-отмена; цвета из темы shell | живёт в долгоживущем `omarchy-shell`, на сессию отдельных процессов нет |
| `deploy/native-osd/` | Fallback OSD на C99: `libwayland-client` + `zwlr_layer_shell_v1` v4 + `wl_shm` + `cairo`/`freetype2`, тот же бинарный протокол кадров, канон вида `Service.qml`, бинарник ~52 КБ, PSS ~2–7 МБ | процесс на сессию, только если резидентный плагин недоступен |
| `src/ui.blood` | legacy TUI-процесс (`--tui`): connect, `A`, парсер кадров (вкл. `'L'`), санитизация, компактный рендер (`ui_live_excerpt`: последняя фраза/хвост ≤120 символов), ≤10 Гц, poll 10 мс | `ui_built` через `pkg/tui` |
| `tray/` (`src/main.blood`, `src/dbus.blood`) | SNI-иконка + dbusmenu «Выйти из приложения»: минимальный D-Bus wire-кодек (SASL EXTERNAL, Hello, RequestName, AddMatch, method call/return) поверх `std.sys.Unix`; рукопожатие/вызовы без внешних зависимостей | отдельный systemd-сервис `blood-dictation-tray` (бинарник `blood_tray`, ~2.5 МиБ RSS) |
| `deploy/blood-tray.py` | legacy python-dbus helper (не используется юнитом) | — |

`deploy/blood-dictation.service` и `deploy/blood-dictation-tray.service` —
раздельные user-юниты; ключ только из `EnvironmentFile`.

## Владельцы состояния

| Состояние | Владелец | Примечание |
|---|---|---|
| Фаза сессии, целевое окно, дедлайн CONNECTING, буфер текста | `Daemon` (`src/daemon.blood`) | единственный писатель; `--toggle` stateless |
| Протокол Live-сессии (`phase`, `doc`, очередь, `tx`) | `LiveTranscriber` | управляется из poll-цикла демона |
| Устройство микрофона | `MicSource` | открывается в `.Toggle`, закрывается на stop/ошибке |
| OSD-соединение, очередь кадров | `UiFootState` под `Mutex` | `tick`/`state`/`interim`/`document`/`level`/`error`/`close` |
| Вид OSD (режим, текст, уровни, таймер) | плагин `medellin17.blood-dictation` в `omarchy-shell` (fallback — процесс `blood-overlay`) | в shell живёт постоянно, поверхность видна только на сессию |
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
- **OSD не на hot-path:** `UiBridge.spawn` сначала пробует фиксированный
  сокет `$XDG_RUNTIME_DIR/blood-dictation-osd.sock` (резидентный плагин
  Quickshell) и шлёт кадры hex-строкой построчно; если сокета нет — fallback
  на per-session `deploy/native-osd/blood-overlay <sock>` (бинарные кадры, `UI_ATTACH_READ_MS = 500`) с ленивым attach.
  На stop/отмене OSD закрывается сразу.
- **OSD по мотивам Handy, но без Tauri/React:** `PanelWindow` размером с
  карточку (слой overlay, низ по центру, keyboard none), скруглённая карточка,
  точка-пульс, 9-столбиковая волна по реальному RMS (`pcm_level_rms` → кадр
  `'L'`), таймер, каретка, ✕-отмена; цвета — из темы Omarchy.
- **OSD-протокол — один на три рендера:** бинарные кадры `S/I/D/E/L/C`
  понимают резидентный Quickshell-плагин (hex-транспорт),
  `deploy/native-osd/blood-overlay` (fallback, бинарные кадры) и legacy `src/ui.blood --tui`.
- **Доставка синхронна в конце сессии:** суммарно ~33 мс типично; при пустом
  финале/отказе/не-речи не вставляем; без целевого окна — только `copy` в буфер.
  Целевое окно фиксируется на старте и перезахватывается на toggle-стопе в
  `RECORDING` (`FocusGuard.capture_target`): переключение в другое окно во
  время диктовки вставляет текст в окно, где нажат стоп, а не в окно старта.
  Если сервер закрыл WS до `turnComplete` (например, `1011 high demand`),
  в `FINALIZING` вставляется `daemon_fallback_text`: последний
  `inputTranscription`, а при его отсутствии — последний принятый
  interim-предпросмотр (`LiveTranscriber.preview`, после фильтров отказов и
  не-речи), как при `FinalizeTimeout`. Реплей PCM (bounded 200 с, 6.4 МиБ в
  `daemon_session`) запускается только если текста нет либо обрыв случился в
  `RECORDING`: `daemon_replay_needed` решает по состоянию и наличию текста,
  `daemon_begin_replay` переоткрывает OSD в `FINALIZING` («Расшифровка…»),
  реплей идёт со скоростью 2.5× один раз на сессию (`DaemonEvent.Replay`);
  при отказе реплея или без PCM — тот же fallback-текст, иначе error-путь
  без вставки.
- **Ошибка после stop видна в OSD:** `UiBridge.close()` на stop закрывает OSD
  и помечает состояние `dead`; при ошибке финализации `UiBridge.error()`
  переоткрывает OSD (`ui_open_session`: резидентный либо нативный fallback), показывает кадр `'E'`
  с dwell ≥2 с и только затем закрывает соединение; legacy TUI ради ошибки
  не поднимается.
- **Ошибки типизированы** (`DaemonError`, `LiveError`, `MicError`) и рендерятся
  без URL/ключа (`daemon_error_message`, `map_error`).

## Известные ограничения и точки пересмотра

- Тёплый транспорт: в IDLE демон держит TCP+TLS-соединение к Gemini; после
  сессии переустанавливает с задержкой 300 мс (быстрый повторный toggle
  не ждёт блокирующего handshake в главном цикле) и раз в 45 с пересоздаёт;
  на toggle — probe 0.2 мс, лог `transport warm_hit=true|false`. На warm-hit
  `dt_ms=0` — TLS-рукопожатие убрано с пути `hotkey → Ready` (остаётся
  `Ready` ~310–410 мс — сеть/сервер); первый toggle сразу после сессии идёт
  холодным путём (~550–650 мс). При мёртвом/отсутствующем тёплом сокете —
  fallback на блокирующий `daemon_establish` (неблокирующий handshake в
  poll-цикле — остаток P2 в docs/perf-plan.md).
- CONNECTING: повторный CTRL+SPACE (Toggle) перезапускает попытку на свежем
  сокете (микрофон/target/OSD и пре-ролл сохраняются), отмена — только ✕ OSD /
  `--cancel`. Transient-ошибки CONNECTING (`Closed` 1007/1011/1015,
  `Disconnected`, `Transport`) дают один авто-retry на свежем сокете
  (`MAX_CONNECT_RETRIES = 1`); отказ `LiveTranscriber.restart` терминален.
  Ошибки `feed`/`eof` больше не теряются; close reason санитизируется
  (`log_sanitize_reason`) и пишется в журнал. Блокирующий `daemon_establish`
  при restart/retry — принятое ограничение (cancel/SIGTERM обрабатываются
  после установления).
- `SMART` — режим по умолчанию (SPEC): возможны переписывание текста и
  ассистентские вставки на шум; смягчено фильтрами, радикально — переход на
  `VERBATIM` по решению пользователя.
- OSD — резидентный плагин Omarchy shell: отдельных процессов на сессию нет,
  `omarchy-shell` добавляет ~4.1 МиБ PSS только на время показа (маленький
  `PanelWindow`; полноэкранный `OverlayWindow` давал +16.4 МиБ). Fallback
  `deploy/native-osd/blood-overlay` (C99 + layer-shell v4) запускается только без плагина
  (PSS ~2–7 МБ на сессию вместо ~47 МБ у прежнего GTK4).
- Кнопка ✕ в OSD отменяет текущую сессию: клик → `CANCEL_BYTE (0x02)` в
  основной сокет → `DaemonEvent.Cancel` → тихо IDLE без вставки, OSD закрыт
  (то же делает CLI `blood_dictation --cancel`).
- `wl-copy` принадлежит cgroup `blood-dictation.service`: остановка/рестарт
  сервиса очищает текущий буфер обмена.
- Перф-факты и статусы — [docs/perf-baseline.md](docs/perf-baseline.md);
  исторические баги — [knowledge/bugs.md](knowledge/bugs.md).
