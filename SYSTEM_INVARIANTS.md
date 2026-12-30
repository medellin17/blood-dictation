---
confidence: high
status: active
last_verified: 2026-12-27
---

# SYSTEM_INVARIANTS — Blood dictation

Только проверяемые табу. Нарушение = регрессия.

| # | Правило | Почему | Проверка |
|---|---|---|---|
| 1 | Ключ `GEMINI_API_KEY` никогда не попадает в логи, ошибки, TUI; URL и ключ вырезаны едиными мапперами | Утечка секрета | `grep -R "key=" src/ deploy/` и тесты `daemon_error_message`/`map_error`; в журнале нет `key=` |
| 2 | После `snd_pcm_open`/`set_params` обязательно `snd_pcm_start` до poll | PipeWire-alsa capture остаётся PREPARED, poll-фд молчит → `mic_chunks=0` | `blood test`; живой прогон: `mic_chunks>0` |
| 3 | `wl-copy` не убивать `abort()` после спавна: только `detach()` (без `kill(-pgid)`) | Форкнутый потомок держит буфер; abort чистит буфер → пустая вставка | `deliver clipboard_owned=true`; `wl-paste -n -t text/plain` содержит текст |
| 4 | Не вставлять пустой финал, ответы-отказы ассистента и не-речь (только эмодзи/знаки без букв/цифр) | В окно попадает мусор вместо диктовки | `blood test` (фильтры `live_is_assistant_refusal`, `live_is_non_speech`, `EmptyTranscript`) |
| 5 | `FocusGuard.restore` подтверждает `activewindow.address == target`; слепая вставка при отсутствии цели запрещена (только `Sink.copy`) | Текст уходит не в то окно / теряется | тесты FocusLost; `deliver focus_restored=true`; `wl-paste` после FocusLost |
| 6 | Ожидание завершившихся потомков — только реальный reap `waitpid(-1, ..., WNOHANG)`; `wait_no_reap` (WNOWAIT) в цикле запрещён | WNOWAIT не пожинает → бесконечный busy-loop вешает демон | `blood test`; после сессии нет растущих зомби `foot`, сервис отвечает на toggle |
| 7 | После теста с null sink default source возвращён на `alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback` | Ломается звук пользователя | `pactl get-default-source` |
| 8 | `SPEC.md` и `PLAN.md` не редактируются без явной команды пользователя | Рабочий контракт задачи | `git diff -- SPEC.md PLAN.md` пуст |
| 9 | OSD: слой `overlay`, keyboard focus none (не забирает фокус), цвета только из темы Omarchy; резидентный плагин Omarchy shell на сессию не плодит процессов, нативный fallback `deploy/native-osd/blood-overlay` (`set_keyboard_interactivity(NONE)`, layer-shell ≥v4) выходит после `Close`/EOF | Оверлей не должен ломать ввод/фокус и висеть в памяти после сессии | `ps` после сессии без `blood-overlay`; `WlrKeyboardFocus.None` в `deploy/omarchy-plugin/blood-dictation/Service.qml` и `KEYBOARD_INTERACTIVITY_NONE` в `deploy/native-osd/osd.c`; live-скриншоты |
| 10 | Тёплый TCP/TLS-сокет перед использованием на toggle проверяется `daemon_warm_probe` (0.2 мс); мёртвый/с отсутствием — закрывается и заменяется свежим `daemon_establish`, ошибка установления → `Failed(Transport)` и IDLE; после штатной сессии прогрев отложен на 300 мс, после ошибки — на 60 с; `daemon_establish` ограничивает TCP connect 3 с и TLS handshake 5 с; restart/retry всегда используют свежий сокет | Слепое использование протухшего сокета/утечка linear `http.Socket`; блокировка главного цикла после сессии на всё время SYN-таймаута | `blood check` (linear consumption), `perf stage=transport warm_hit=...`, live null-sink |
| 11 | Toggle в CONNECTING перезапускает попытку (не отменяет); Cancel/`--cancel` — отмена. Restart/retry только при daemon-state CONNECTING, `ChunkQueue` сохраняется, `retries_left ≤ 1` и сбрасывается на новом Toggle из Idle, `FailedTerminal` не ретраится; `ConnectTimeout` даёт один авто-retry на свежем сокете; close reason в журнале проходит `log_sanitize_reason` (нет `key=`/URL/ключа) | Потеря пре-ролла/молчаливая отмена; утечка секрета в лог; маскировка ошибки рекурсивным retry | `blood test` (`daemon_tests`, `live_tests`, `main_tests`), `grep key= journal` пуст |

Таргетные файлы: `src/$1`; при изменении инварианта обновить эту таблицу и
`docs/wire-contract.md` (факт с источником).
