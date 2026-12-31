# Bugs: симптом → корень → фикс

append-only; новые записи сверху. Дата, источник (`файл:строка`/journal/живой тест).

## 2026-12-31 — длинная диктовка вставилась только со второго CTRL+SPACE
- Симптом: надиктован большой текст, превью показывало всю фразу, стоп →
  вставки нет, буфер обмена пуст; повторный CTRL+SPACE вставляет текст.
- Корень: на стопе `16:40:09` Gemini закрыл WS `1011 high demand` до
  `turnComplete` (`16:40:10`); `inputTranscription` не пришёл, а
  `interimInputTranscription` в демоне не сохранялся. `daemon_replay_on_close`
  запустил реплей 4 348 800 байт (136 с аудио) со скоростью 2.5× ≈ 54 с с
  закрытым OSD (`UiBridge.close()` на стопе и в `daemon_begin_replay`) и
  нетронутым буфером. Повторный CTRL+SPACE в `16:41:03` попал в `RECORDING`
  реплея, форсировал `activityEnd` → `Final` → вставка в `16:41:04`
  (хвост реплея ~1,5 с мог не доиграть).
- Альтернатива, отвергнутая как основная: потеря самого toggle или сбой
  `wl-copy` — опровергнута журналом (`toggle state=FINALIZING` в 16:40:09,
  `deliver clipboard_owned=true` в 16:41:04). Другая реальная причина
  молчаливой потери текста — `Final("")` при пустой `inputTranscription`
  (`15:20:22`, `final_deliver dt_ms=0`), осталась без изменений по инварианту 4.
- Фикс: `LiveTranscriber.last_interim`/`preview()` (после фильтров отказов и
  не-речи), `daemon_fallback_text` для `.Failed`/`.FinalizeTimeout` в
  `FINALIZING`, `daemon_replay_needed` не реплеит на стопе при наличии текста,
  `daemon_begin_replay` переоткрывает OSD (`FINALIZING` → «Расшифровка…»),
  убран лишний WS-probe после `quit` (двойной `event=replay`). Источник:
  journal 31.12 16:37:53–16:41:04, `src/live.blood`, `src/daemon.blood`,
  `src/main.blood`, `docs/wire-contract.md` §9.9, `blood test` 76/76.

## 2026-12-29 — частый 1011: high demand на gemini-transcribe-live-1
- Симптом: WS закрывается `1011` в случайный момент (и через 2 с, и на 25-й,
  и после стопа); текст теряется, фразу приходится диктовать заново.
- Корень: `reason=This model is currently experiencing high demand. Spikes in
  demand are usually temporary. Please try again later.` — серверный
  `429/RESOURCE_EXHAUSTED`, маппится Live API в close `1011`; не транспорт,
  не лимит 10 мин, не протокол `activityEnd`.
- Фикс: локальный bounded-буфер PCM (200 с / 6.4 МиБ) + `DaemonEvent.Replay` —
  записанное аудио один раз отправляется в свежую Live-сессию с пайсингом
  2.5×, затем обычная вставка в исходное окно. Источник: journal 29.12
  18:16:44/18:36:53/18:37:00, `docs/plan-pcm-replay.md`, `src/main.blood`,
  `src/daemon.blood`, `blood test` 68/68.

## 2026-12-29 — стоп после диктовки молча не вставил и не скопировал текст
- Симптом: расшифровка шла (interim), второй CTRL+SPACE → `FINALIZING`, но
  вставки нет, буфер обмена не обновлён; Ctrl+V/Super+V вставляют старое.
- Корень: Gemini закрыл WS кодом `1011` до `turnComplete` (`17:58:11`);
  `daemon_finalizing_effects(.Failed)` не использовал накопленный
  `LiveTranscriber.text`, а `event=error` не логировал close reason; кроме
  того `UiBridge.close()` на stop выставлял `dead=true`, поэтому
  `UiBridge.error()` позже молча возвращался без кадра `'E'`.
- Фикс: при обрыве в `FINALIZING` вставляется последний `inputTranscription`
  (как при `FinalizeTimeout`), без текста — error-путь; `event=error` пишет
  `reason=` через `log_sanitize_reason`; `UiBridge.error()` переоткрывает
  резидентный OSD для показа `'E'`. Источник: journal 29.12 17:57:43–17:58:11,
  `src/daemon.blood`, `src/main.blood`, `src/uibridge.blood`,
  `src/daemon_tests.blood`, `blood test` 66/66.

## 2026-12-29 — первый запуск WS 1007 / повторное нажатие не подключает
- Симптом: первый запуск падает с `WebSocket закрыт кодом 1007`; повторное
  нажатие показывает CONNECTING и возвращается в IDLE / висит ~12 с.
- Корень: (1) `_eerr`/`_ferr` из `LiveTranscriber.feed/eof` терялись в
  `daemon_session`, ошибка не доходила до `daemon_handle`; (2) после сессии
  `daemon_warm_maintain` блокировал главный цикл на DNS/TCP/TLS (~200–300 мс),
  нажатия копились в backlog; (3) `Connecting + Toggle` означал отмену —
  повторный хоткей молча отменял подключение; (4) не было авто-retry на
  transient close 1007 и не логировались `ConnectTimeout`/reason close-кадра.
- Фикс: `Connecting + Toggle → Connecting` (restart_gen, свежий сокет,
  `LiveTranscriber.restart` с сохранением `ChunkQueue`); retry×1 для
  1007/1011/1015/Disconnected/Transport; отложенный warm 300 мс и
  `warm_hit`; `FailedTerminal` для отказа restart; санитайзер reason;
  обработка `feed/eof` ошибок. Источник: `src/main.blood`, `src/daemon.blood`,
  `src/live.blood`, `src/*_tests.blood`, journal 29.12 11:56, живой null-sink
  прогон 12:50 (`event=restart`, `attempt=1`, `warm_hit=false`, `event=ready`).

## 2026-12-27 — стоп диктовки возвращает в окно старта
- Симптом: CTRL+SPACE в окне A, переключение в B, CTRL+SPACE в B — фокус и
  вставка возвращаются в A.
- Корень: `target_addr` фиксировался только в `daemon_idle_effects` на старте;
  `daemon_recording_effects(.Toggle)` цель не обновлял.
- Фикс: на `.Toggle` в `RECORDING` `FocusGuard.capture_target()` заново
  записывает `target_addr` — окно, где нажат стоп; `restore` подтверждает его.
- Источник: `src/daemon.blood`, `src/daemon_tests.blood` (`handle: stop toggle
  re-captures target`), `blood test` 59/59.

## 2026-12-27 — демон зависает после первой сессии, systemd `deactivating`
- Симптом: после сессии `--toggle` висят, CPU ~20%, `systemctl stop` не
  завершает сервис (`stop-sigterm`), зомби `foot` копятся.
- Корень: `daemon_reap_children` использовал `std.sys.wait_no_reap` — это
  WNOWAIT (не пожинает), возвращал того же ребёнка бесконечно.
- Фикс: цикл `std.sys.ProcSys.wait(-1, mut st, WNOHANG)` до `pid <= 0`.
- Источник: `src/main.blood`, journal 2026-12-27 11:47.

## 2026-12-27 — в окно вставляется ассистентский ответ / эмодзи «👁»
- Симптом: в тишине/шуме вставляется «I am ready to help. Please provide the
  text…» или `👁`/`👀`.
- Корень: SMART voice-edit кладёт ответ модели в `inputTranscription`;
  фильтр ловил только отказы.
- Фикс: расширен `live_is_assistant_refusal`; добавлен `live_is_non_speech`
  (текст без букв/цифр — эмодзи/знаки/пробелы — отбрасывается; VS16
  U+FE00–FE0F не считается буквой).
- Источник: `src/live.blood`, `src/live_tests.blood`.

## 2026-12-27 — «пробел периодически не работает»
- Симптом: после диктовки Space превращается в CTRL+SPACE (хоткей) и
  «съедается», иногда запускается новая сессия.
- Корень: `wtype -M ctrl v` без явного release; при сбое/гонке Ctrl остаётся
  залипшим в Hyprland.
- Фикс: `wtype -M ctrl v -m ctrl`; ручной сброс `wtype -m ctrl`.
- Источник: `src/deliver.blood`.

## 2026-12-27 — OSD «долго закрывается» / не показывает текст сразу
- Симптом: после второго CTRL+SPACE окно висит до финала; текст/состояние
  не появляются до первого interim.
- Корень: TUI attach ждался синхронно; ошибки держали dwell 2 с; TUI получал
  снапшот только при первом кадре от сервера.
- Фикс: attach ленивый (`UiBridge.tick` из poll-цикла), `UiBridge.state`
  обновляет снапшот, OSD закрывается сразу на stop/отмене (`UiBridge.close`),
  poll TUI 10 мс.
- Источник: `src/uibridge.blood`, `src/daemon.blood`, `src/main.blood`, `src/ui.blood`.

## 2026-12-27 — иконки трея нет после входа
- Симптом: `blood-tray: StatusNotifierWatcher не найден — иконка не появится`.
- Корень: трей стартовал раньше Quickshell-вотчера и сдавался.
- Фикс: retry каждые 2 с + перерегистрация по `NameOwnerChanged`.
- Источник: `deploy/blood-tray.py` (исторический python-хелпер; актуальный Blood-трей — `tray/src/main.blood`), journal 11:22:09.

## 2026-12-27 — `mic_chunks=0`, WS 1007
- Корень: pipewire-alsa capture остаётся PREPARED до первого чтения; poll-фд
  молчит.
- Фикс: `snd_pcm_start` в `PcmDevice.Alsa.open_capture`.

## 2026-12-27 — буфер пуст, вставка не работает
- Корень: `child.abort()` при `own_group: true` убивает форкнутый `wl-copy`,
  держащий буфер; `wl-paste` без `-n` добавляет `\n`.
- Фикс: `detach()` вместо `abort()`, `wl-paste -n -t text/plain`, retry до 800 мс.

## 2026-12-27 — `focus_restored=false` в Hyprland 0.56 Lua
- Корень: `hl.dsp.focus(...)` возвращает диспетчер, не исполняет.
- Фикс: `hl.dispatch(hl.dsp.focus({window='address:...'}))`, повтор ≤300 мс;
  сейчас сначала проверка activewindow, eval только при несовпадении.

## 2026-12-27 — `--toggle` поднимает второй демон
- Корень: `std.os.args()` без имени программы; режим читали из `args[1]`.
- Фикс: `app_mode_of` читает `args[0]`.
