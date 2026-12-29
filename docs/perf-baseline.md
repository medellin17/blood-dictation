# Перф-бейзлайн (Карточка 4)

Дата: 2026-12-27. Машина: Hyprland 0.56 (Lua), Omarchy, ядро Arch,
монитор DP-2 2560×1440@180. Бинарник: `blood build -o blood_dictation`
(Blood v0.0.23; после миграции на v0.0.25 — §6), systemd `--user` сервис
`blood-dictation`.

Статусы: `ПОДТВЕРЖДЕНО` — замер personally по journal/systemd/ps;
`НЕ СНЯТО` — данных для статистики недостаточно.

## 1. IDLE (60 с, без сессий)

Команда: `systemctl --user restart blood-dictation` → замер `MemoryCurrent`,
`ps -o rss,pcpu`, `CPUUsageNSec` в t=0 и t=60 с (ПОДТВЕРЖДЕНО):

| Метрика | t=0 | t=60 с |
|---|---|---|
| `MemoryCurrent` (cgroup) | 405 504 B | 299 008 B |
| RSS (`ps`) | 4300 KiB | 4300 KiB |
| `%CPU` (`ps`, среднее за жизнь) | 0.0 | 0.0 |
| `CPUUsageNSec` (накопительно) | — | 6 163 000 ns (~6.2 мс за 61 с) |

Вывод: демон резидентный, в IDLE не опрашивает внешние устройства и не
потребляет измеримого CPU; память стабильна (~4.2 MiB RSS).

## 2. Одна сессия с 10-секундной фразой

Стенд (ПОДТВЕРЖДЕНО): `pactl load-module module-null-sink sink_name=blood_probe`,
`default source = blood_probe.monitor`, `paplay --device=blood_probe
/tmp/opencode/blood-smoke/phrase10s.wav` (10.000 с, 16 kHz s16le mono,
нарезано из `Obsidian/raw/assets/voice-2026-09-30-walk-ulyana-part1.ogg`).
После замера default source возвращён на
`alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback`,
null sink выгружен.

Журнал (`journalctl --user -u blood-dictation`, ПОДТВЕРЖДЕНО):

```text
02:13:42 toggle state=CONNECTING dropped=0
02:13:42 mic_reg fd=19
02:13:43 event=ready
02:13:44 event=interim
02:13:53 toggle state=FINALIZING dropped=0
02:13:53 deliver clipboard_owned=true
02:13:53 deliver focus_restored=true
02:13:53 deliver paste_sent
02:13:53 event=final
02:13:53 session end state=IDLE dropped=0 sent=284800 mic_chunks=89
```

| Метрика | Значение (один прогон) | Источник |
|---|---|---|
| hotkey → `event=ready` | <1 с (между секундами 42 и 43) | journal |
| hotkey → `event=interim` | ~2 с (секунда 44) | journal |
| stop → доставка (`deliver paste_sent`) + `event=final` | <1 с (все в секунде 53) | journal |
| PCM отправлено | 284 800 B (89 кадров × 3200 B ≈ 8.9 с) | `session end` |
| dropped | 0 | `session end` |
| содержимое буфера | непустой кириллический транскрипт | `wl-paste -n -t text/plain` |

Примечание: точность журнала systemd — 1 с, поэтому p50/p95 задержек
**НЕ СНЯТО** (нужен серийный прогон с монотонными метками времени в демоне;
в текущей версии логируются только состояния и секунды journald). Оценка
«~250–350 мс типично» из раздела SPEC не подтверждена этим замером.

## 3. Регрессии, найденные при снятии бейзлайна (все ПОДТВЕРЖДЕНО)

| Симптом | Корень | Фикс |
|---|---|---|
| `mic_chunks=0`, WS 1007 ~10 с | pipewire-alsa capture остаётся `PREPARED` до первого чтения; poll-фд молчит → дедлок | `snd_pcm_start(h)` в `PcmDevice.Alsa.open_capture` (`src/mic.blood`), FFI в `src/alsa.blood` + `package.blood`; probe: 0 событий за 5 с до start, 20 после |
| Вставка не работает, буфер пуст | `child.abort()` при `own_group: true` шлёт `kill(-pgid)` и убивает форкнутый `wl-copy`, держащий буфер | `child.detach()` в `Sink.Real.deliver` (`src/deliver.blood`) |
| `deliver clipboard_owned=false` | `wl-paste` без `-n` добавляет `\n` (19 B → 20 B), сравнение `out.stdout == text` ложно всегда | `-n` в `clipboard_matches` + retry до 800 мс на асинхронное завладение буфером |
| `deliver focus_restored=false` | Hyprland 0.56 Lua: `hl.dsp.focus(...)` возвращает диспетчер, а не исполняет его; `eval` отвечал `ok` без смены фокуса | `hl.dispatch(hl.dsp.focus({window='address:...'}))` в `FocusGuard.restore` (`src/focus.blood`) + повтор в цикле ≤300 мс |

## 4. Ограничения

- Синтетический ввод `wtype -M ctrl v` уходит из демона (`deliver paste_sent`,
  exit 0), но тестовое окно `foot` с `clipboard-paste=Control+v` не показало
  вставленный текст в файл-приёмник (`ГИПОТЕЗА`: особенность IME/фокуса foot
  при программном `hl.dispatch`, не подтверждено). Факт копирования в буфер
  и возврата фокуса подтверждён; вставка в реальное приложение проверяется
  пользователем.
- **Приоритет №1 (пользователь, 2026-12-27): «очень долго старт после CTRL+SPACE».**
  Известные вклады (`ПОДТВЕРЖДЕНО` по `src/main.blood`, `src/uibridge.blood`):
  `daemon_establish()` блокирующе делает DNS→TCP→TLS до входа в poll-цикл
  (дедлайн handshake 15 с), затем upgrade → `setupComplete`/`Ready`;
  `UiBridge.spawn` ждёт attach ≤500 мс; poll-слайс 25 мс + WS-probe 30 мс.
  p50/p95 не сняты. Ускорение — отдельная задача.
## 5. Замер после оптимизации (2026-12-27, тот же день)

Статусы: `ПОДТВЕРЖДЕНО` — замер по `perf stage=...` из journal (тихие сессии,
реальный микрофон; доставка пустого финала). `ГИПОТЕЗА` — не замерено.

Что изменено по коду (`ПОДТВЕРЖДЕНО` сборкой/тестами):

- `UiBridge.spawn` больше не ждёт attach (раньше — блокирующе до 500 мс);
  attach ленивый (`tick` из poll-цикла + первый кадр), поэтому OSD получает
  снапшот состояния сразу после подключения `foot`, не дожидаясь interim.
- `daemon_idle_effects`: микрофон открывается первым, до `hyprctl`/TUI/сети.
- `POLL_SLICE_MS` 25 → 5, `WS_PROBE_WAIT_NS` 30 → 2 мс.
- `FocusGuard.restore`: сначала проверка `activewindow`, eval только если
  фокус не на цели; `clipboard_matches`: пауза 8 мс между попытками.
- `wtype`: явный `-m ctrl` после вставки (защита от залипшего Ctrl).
- TUI закрывается сразу на stop (`FINALIZING`) и при отмене в `CONNECTING`;
  OSD не висит до финала/ошибки.
- `blood-tray.py`: retry регистрации у StatusNotifierWatcher и повторная
  регистрация при его перезапуске (после boot вотчер поднимался позже трея —
  иконки не было).
- OSD (2026-12-27): `deploy/blood-overlay.py` (GTK4 layer-shell, cairo) —
  спавн асинхронный, на путь `hotkey→Ready` не влияет; во время сессии
  PSS ~47 МБ / RSS ~110 МБ (замер `smaps_rollup`, fake-сессия), после `C`
  процесс выходит. Живой прогон (null-sink): hotkey→Ready 523 мс,
  toggle_handle 15 мс, stop→paste 34 мс, `mic_chunks=32`, вставка/буфер
  `clipboard_owned=true` (ПОДТВЕРЖДЕНО journal + скриншоты `grim`).
- Зомби-потомки `foot`/`wl-copy` пожинаются `waitpid(-1, WNOHANG)` после
  сессии. Важно: `std.sys.wait_no_reap` — это WNOWAIT (не пожинает!) и в
  цикле давал вечный busy-loop: демон зависал после первой сессии
  (`deactivating/stop-sigterm`, CPU ~20%, `--toggle` висли). Исправлено на
  `std.sys.ProcSys.wait(-1, ..., WNOHANG)` (ОПРОВЕРГНУТО: wait_no_reap).
- `live_is_non_speech`: текст без букв/цифр (только эмодзи/знаки, живой случай
  «👁» / «👀» на шум) в interim/inputTranscription отбрасывается.
- Фильтр `live_is_assistant_refusal` расширен ассистентскими заготовками
  (живой случай: «I am ready to help. Please provide the text…» в тишине).

Замеренные отрезки (3 серии по 6 сессий, journal `perf stage=`):

| Метрика | Значение | Статус |
|---|---|---|
| `toggle_handle` (микрофон + capture_target + spawn) | 11–13 мс | ПОДТВЕРЖДЕНО |
| `est_dns` | 1–2 мс | ПОДТВЕРЖДЕНО |
| `est_trust` (TrustStore.system) | 0–1 мс | ПОДТВЕРЖДЕНО |
| `est_tcp` | 11–13 мс | ПОДТВЕРЖДЕНО |
| `est_tls` (TLS-handshake, блокирующий) | 186–383 мс (типично ~220) | ПОДТВЕРЖДЕНО |
| `hotkey → Ready` (`total_ms`) | 523–555 мс, выброс 786–803 мс | ПОДТВЕРЖДЕНО |
| `stop → paste_sent` (доставка) | 33–34 мс (copy 18, clipboard 2, focus 3, paste 8) | ПОДТВЕРЖДЕНО |
| `hotkey → first interim` (с речью) | не снято после правок | ГИПОТЕЗА |

Остаток: TLS-handshake ~200–400 мс (блокирующий `daemon_establish`), затем
~280 мс сеть/сервер до `setupComplete`. Кандидат следующего шага —
неблокирующий handshake в poll-цикле (убирает блокировку toggle/ALSA, но не
сетевые RTT) и/или предподключение транспорта.

- Интермиттентное «блокирование пробела» при старте (`ГИПОТЕЗА`):
  `daemon_establish()` выполняет DNS→TCP→TLS блокирующе, и в это окно сокет
  toggle не опрашивается (нажатие откладывается либо, в CONNECTING, отменяет
  сессию). Статистически не воспроизведено; отдельная задача, не закрыта
  этой карточкой.

## 6. Замер после миграции Blood v0.0.23 → v0.0.25 (2026-12-27)

Стенд: null-sink `blood_probe` (`default source = blood_probe.monitor`),
WAV `/home/medellin17/.local/share/com.pais.handy/recordings/handy-1797667166.wav`
(16 kHz s16le mono, 6.8 с), цель вставки — окно GTK4 `Gtk.TextView`
(`Ctrl+V` обрабатывается штатно). После замеров default source возвращён на
`alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback`,
null-sink выгружен, `blood-overlay.py`/`foot` завершены. Все цифры —
`ПОДТВЕРЖДЕНО` по `journalctl --user -u blood-dictation` (`perf stage=`),
один устойчивый прогон:

| Метрика | v0.0.25 | Ориентир v0.0.23 (§5) | Статус |
|---|---|---|---|
| `toggle_handle` | 13 мс | 11–15 мс | ПОДТВЕРЖДЕНО |
| `est_tls` | 215 мс | 190–380 мс | ПОДТВЕРЖДЕНО |
| `hotkey → Ready` (`total_ms`) | 543 мс | 520–560 мс | ПОДТВЕРЖДЕНО |
| `stop → paste_sent` (`deliver_paste total_ms`) | 34 мс | ~34 мс | ПОДТВЕРЖДЕНО |
| `deliver` | `clipboard_owned=true`, `focus_restored=true`, `paste_sent` | — | ПОДТВЕРЖДЕНО |

Примечания:
- Первый же прогон на v0.0.25 дал сетевой выброс `est_tls 2103 мс`,
  `hotkey→Ready 4032 мс` (сессия до Ready); повторный прогон — 543 мс.
  Отнести выброс к компилятору оснований нет (`ГИПОТЕЗА`: сетевой RTT).
- Отмена (`--cancel`): `cancel state=IDLE`, буфер `wl-paste` не изменён,
  вставки нет, оверлей закрыт (`ПОДТВЕРЖДЕНО`).
- Вставка проверена в GTK4-приёмнике: `paste_gtk.txt` и `wl-paste` совпали
  с транскриптом (`ПОДТВЕРЖДЕНО`).


## 7. Тёплое предподключение TCP/TLS + трей на Blood (2026-12-27)

Статусы: `ПОДТВЕРЖДЕНО` — живой null-sink прогон на этой машине (тишина,
доставка пустого финала; default source возвращён, null sink выгружен).

- `src/main.blood`: в IDLE демон держит `Option<http.Socket>` (TCP+TLS), probe
  `daemon_warm_probe` 0.2 мс; после сессии и раз в 30 с — `daemon_warm_maintain`
  (живой оставляется, мёртвый закрывается и переустанавливается). На toggle
  тёплый сокет идёт в `daemon_session` без `daemon_establish`; журнал:
  `perf stage=transport warm=true|false dt_ms=<n>`.

| Метрика | До (p50, §5/§6) | После (ПОДТВЕРЖДЕНО) |
|---|---|---|
| `transport` на hotkey | `establish` 239–252 мс (`est_tls` 226) | 0 мс (`warm=true`) |
| `hotkey → Ready` (`total_ms`) | 543–548 мс | 410, 513, 313 мс (три прогона: сразу, после сессии, после 35 с IDLE) |
| `stop → deliver` | 34 мс | 0 мс на пустом финале (фильтр `EmptyTranscript`) |
| RSS/CPU демона после сессий+warm | 4.1 МиБ RSS / 1.6 МиБ PSS, CPU ~0 | 9.8 МиБ RSS / 4.5 МиБ PSS (TLS-сессия warm), CPU в IDLE ~1 пробa/30 с |

- `tray/`: `blood_tray` на Blood заменил python-dbus helper: RSS 2.4 МиБ
  (было 28.5 МиБ), PSS ~2 МиБ (было 15.8 МиБ), 1 поток, CPU ~0;
  зарегистрирован у `org.kde.StatusNotifierWatcher`, `GetAll`/`GetLayout`/
  `GetGroupProperties`/`GetProperty` проверены `gdbus`; `tray` тесты 4/4.


## 8. Резидентный OSD в Omarchy shell (2026-12-27)

Статусы: `ПОДТВЕРЖДЕНО` — живые null-sink прогоны (тишина, пустой финал) и
`grim`-скриншоты; default source возвращён, null sink выгружен.

- `deploy/omarchy-plugin/blood-dictation/` (`medellin17.blood-dictation`):
  Quickshell `SocketServer` на `$XDG_RUNTIME_DIR/blood-dictation-osd.sock`,
  `PanelWindow` размером с карточку (anchors bottom/left, margins, слой
  overlay, keyboard none). Демон `UiBridge.spawn` сначала подключается к
  этому сокету (hex-кадры построчно), fallback — Python/GTK4.
- Живой прогон: `pgrep blood-overlay` во время сессии — пусто; на сессию не
  запускается ни одного процесса; OSD рисуется в `omarchy-shell` (скриншот
  `grim`), сокет создан, закрытие по `C`.
- Память `omarchy-shell` (smaps_rollup, до/во время/после):
  PSS 360.9 → 365.0 МБ (+4.1 МБ на время показа) → 357.7 МБ после скрытия;
  полный `OverlayWindow` давал +16.4 МБ (полноэкранный буфер ~14.7 МБ), поэтому
  поверхность уменьшена до размера карточки. Для сравнения: старый
  Python/GTK4-оверлей — отдельный процесс с пиком cgroup ~48.7 МБ на сессию.

## 7. Стабильность CONNECTING (2026-12-29)

- После сессии warm-прогрев отложен на 300 мс: первый toggle сразу после
  сессии идёт холодным путём (~304 мс TLS + Ready, живой замер 12:50:
  `warm_hit=false attempt=1`, `ready total_ms=823` при ручном restart),
  после паузы >300 мс — `warm_hit=true`, `dt_ms=0`.
- Живой null-sink 12:50: повторный toggle в CONNECTING → `event=restart`,
  новая попытка `attempt=1`, `event=ready`, `mic_chunks=11`, `dropped=0`.
- Логи для замеров: `perf stage=transport warm_hit=... attempt=...`,
  `establish ... attempt_ms=...`, `ready ... attempt=N`.
