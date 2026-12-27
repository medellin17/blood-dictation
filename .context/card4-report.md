# Отчёт Карточки 4 (демон, хоткей, TUI, доставка, трей)

Дата: 2026-12-27. Статусы: `ПОДТВЕРЖДЕНО` / `ГИПОТЕЗА` / `ОПРОВЕРГНУТО`.

## Что сделано

| Файл | Изменение |
|---|---|
| `src/main.blood` | entry `daemon` / `--toggle` / `--tui`; poll-цикл сессии (`daemon_session`), резидентность демона, app_mode_of из `args[0]`, `daemon_log` |
| `src/daemon.blood` | состояния, таблица переходов, typed-ошибки, эффекты через seam'ы |
| `src/mic.blood`, `src/alsa.blood`, `package.blood` | `snd_pcm_start` после open/set_params (фикс дедлока poll-фд) |
| `src/focus.blood` | `hl.dispatch(hl.dsp.focus(...))` + повтор ≤300 мс |
| `src/deliver.blood` | `detach()` вместо `abort()`, `wl-paste -n` + retry 800 мс, лог шагов |
| `src/uibridge.blood`, `src/ui.blood` | TUI-процесс, per-session сокет, протокол кадров (без изменений в этой части) |
| `deploy/blood-dictation.service` | systemd user service, 0600 env, Restart=on-failure |
| `deploy/blood-dictation-tray.service`, `deploy/blood-tray.py` | SNI-иконка + «Выйти из приложения» |
| `deploy/hyprland-bind.conf` | CTRL+ESPACE, windowrule OSD |
| `~/.config/hypr/bindings.lua`, `hyprland.lua` | CTRL+SPACE → `--toggle`; OSD `blood-dictation-tui` 1000×200 внизу |
| `docs/wire-contract.md` §9, `docs/perf-baseline.md` | факты с источниками, перф-замеры |

## Отклонения от SPEC/PLAN (согласованы с пользователем)

1. Хоткей **CTRL+SPACE** вместо SUPER+SPACE (SUPER+SPACE оставлен Omarchy menu).
2. `wl-copy --sensitive` вместо `--paste-once` (`--paste-once` выходит после
   stdin и не отдаёт буфер — `ОПРОВЕРГНУТО` живым тестом).
3. Трей — отдельный systemd user service с python-dbus (у Blood нет D-Bus
   в stdlib), а не spawn из демона.
4. TUI-окно — маленький OSD внизу по центру (решение пользователя).

## Ключевые баги, найденные и закрытые живым прогоном (все ПОДТВЕРЖДЕНО)

1. **app_mode_of**: `std.os.args()` без имени программы → `args[0]`, иначе
   `--toggle` поднимал второй демон и топтал сокет.
2. **Резидентность**: отдельный флаг `signaled` — сессия больше не роняет демон.
3. **WS-probe deadline**: от свежего `std.sys.Clock.now()`, иначе Ready не приходил.
4. **Mic poll deadlock**: pipewire-alsa capture остаётся PREPARED до первого
   чтения → poll-фд молчит (`mic_chunks=0`, WS 1007). Фикс: `snd_pcm_start`.
   Probe: 0 событий за 5 с до start, 20 после; в демоне `mic_chunks=89`.
5. **`wl-copy` убит своим же `abort()`**: `own_group: true` → `kill(-pgid)` убивает
   форкнутого держателя буфера. Фикс: `detach()`.
6. **`wl-paste` добавляет `\n`**: `clipboard_matches` был всегда false →
   `DeliverError` на каждой сессии. Фикс: `-n` + retry 800 мс.
7. **Фокус Hyprland 0.56**: `hl.dsp.focus(...)` возвращает диспетчер, а не
   исполняет; `eval` отвечал `ok` без переноса фокуса. Фикс: `hl.dispatch(...)`.
8. **Трей-хелпер**: неверная сигнатура `GetGroupProperties` (`aas` вместо
   `ai`+`as`), `RegisterStatusNotifierItem` один аргумент, `dbus.Variant`
   отсутствует в python-dbus 1.5. Исправлено; иконка зарегистрирована,
   «Выйти» останавливает оба сервиса.

## Проверки

- `blood check` — ok; `blood lint` — exit 0 (7 принятых advice);
  `blood test` — `50/50 passed, failed=0`; `blood build -o blood_dictation` — ok.
- `systemctl --user is-active blood-dictation blood-dictation-tray` — active/active.
- Трей: `org.blood.Dictation/org/blood/Dictation` в
  `RegisteredStatusNotifierItems`; `Activate` → оба inactive, запись исчезла.
- E2E (10 с фраза): `deliver clipboard_owned=true`, `focus_restored=true`,
  `paste_sent`, `event=final`, `dropped=0`, `sent=284800 B`, `mic_chunks=89`,
  `wl-paste -n` — непустой кириллический транскрипт (`docs/perf-baseline.md`).
- IDLE 60 с: RSS 4300 KiB, ~6.2 мс CPU / 61 с, память стабильна.
- Окно TUI: `blood-dictation-tui [780,1173] [1000,200] float=True`,
  `no_focus` + `no_initial_focus`; фокус остаётся на целевом окне.
- `hyprctl reload && hyprctl configerrors` — чисто; `hyprctl binds -j` —
  `SPACE 4 'Blood dictation'`, `SPACE 64 'Omarchy menu'`.

## Не закрыто / ограничения (честно)

- Вставка в синтетическое окно `foot`: демон шлёт `wtype -M ctrl v`
  и получает exit 0, но текст в приёмнике не появился — `ГИПОТЕЗА`
  (особенность IME/фокуса foot при программном `hl.dispatch`). Копирование
  в буфер и возврат фокуса подтверждены; финальную вставку в реальное
  приложение проверяет пользователь.
- Интермиттентное «блокирование пробела» при старте: `ГИПОТЕЗА`
  (blocking `daemon_establish()` на ~300 мс, окно не опрашивается;
  либо особенность virt-keyboard). Не воспроизведено статистически.
- p50/p95 задержек не сняты (журнал с точностью 1 с); нужен серийный прогон.
- Карточка 5 (документация/ADR) **не начиналась** — ждёт явного «давай».

## Дозапись после закрытия (2026-12-27)

Исправлено по запросу пользователя: ответы-отказы ассистента в
`inputTranscription.text` при отсутствии голоса больше не вставляются
(`live_is_assistant_refusal` в `src/live.blood` + регресс-тест в
`src/live_tests.blood`; 51/51 тестов зелёные; живой тест тишины: буфер
не изменён, `deliver` не вызывался).

**Записано на потом (не реализовывать без отдельного решения):**
0. **Приоритет №1 (пользователь, 2026-12-27): «очень долго старт после CTRL+SPACE»** —
   нажатие → появление готовности записи занимает слишком долго, субъективно
   мешает диктовке. Известные вклады (ПОДТВЕРЖДЕНО по коду/журналу):
   `daemon_establish()` блокирующе делает DNS→TCP→TLS (~300 мс типово, до 15 с
   дедлайн handshake) **до** входа в poll-цикл; только после handshake уходит
   upgrade и приходит `setupComplete` → `Ready`; параллельно `UiBridge.spawn`
   поднимает `foot` + ждёт attach ≤500 мс; `POLL_SLICE_MS=25` +
   `WS_PROBE_WAIT_NS=30` добавляют ≤55 мс. p50/p95 не сняты (журнал с
   точностью 1 с). Гипотезы ускорения: неблокирующий handshake
   (`connect_start` → poll writable → `tls.io.Handshake`), ранний spawn TUI /
   предподключение транспорта, замер монотонными метками. **Не менять без
   отдельного решения пользователя** (меняет архитектуру `daemon_session`).
1. Расхождение превью `interimInputTranscription` и финала `inputTranscription`
   (SMART переписывает текст; два поля приходят без гарантии порядка,
   `UiBridge.interim`/`document` оба пишут `state.text`).
2. Скорость/нагрузка: убрать лишние `hyprctl`-спавны в `FocusGuard`,
   уменьшить `POLL_SLICE_MS`/`WS_PROBE_WAIT_NS`, снять монотонные p50/p95.
3. Качество распознавания vs satella2 (конфиг Gemini идентичен; разница во
   входе: живой микрофон и 2-с пре-ролл против файла с ровным PCM);
   возможный переход `SMART` → `VERBATIM` (меняет поведение SPEC).
4. Интермиттентное «блокирование пробела» при старте (`ГИПОТЕЗА`:
   blocking `daemon_establish()`).
