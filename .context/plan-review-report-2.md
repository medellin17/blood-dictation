VERDICT: fail
ARCHITECTURE: needs-work

# Повторное ревью: blood-dictation (проходы 0 и E3 + проверка закрытия находок)

Прочитаны заново: `Projects/blood-dictation/SPEC.md` (170 строк) и `PLAN.md` (237 строк).
Факты сверены вне проекта: `ai.google.dev/api/live` (`interimInputTranscription`,
`inputTranscription`, `BidiGenerateContentSetupComplete`, 120-секундный inactivity-таймаут,
Ping/Pong его не сбрасывают), Blood `dev` (`pkg/http/client/ws_client.blood`,
`pkg/audio/core/ring.blood`, `pkg/tui/README.md`, `std/sys/{poll,unix}.blood`,
`skills/blood/SKILL.md`, `pkg/tls/io/stream.blood`), референс satella2, окружение машины.

Проверено локально (read-only):
- `foot 1.28.0`: `--app-id=ID` есть;
- `Hyprland 0.56.2`: в бинаре есть строки `no_focus`, `no_initial_focus`, `windowrulev2` —
  имя правила `no_focus` правдоподобно (runtime-проверка всё равно Карточка 4);
- `systemctl --user show-environment`: есть `WAYLAND_DISPLAY=wayland-1`, `XDG_RUNTIME_DIR`
  и **`HYPRLAND_INSTANCE_SIGNATURE`** (значит, `FocusGuard` из `systemd --user` достижим),
  `hyprctl` в `/usr/bin`;
- `wl-copy` поддерживает `--paste-once`, `--foreground`, `--sensitive`;
- `wtype` без аргументов печатает только `Usage: wtype <text-to-type>` — синтаксис
  `wtype -M ctrl v` подтверждается только живьём (как и записано в SPEC §9).

---

## 1. Закрытие прошлых находок

| Id | Находка | Статус | Где закрыто |
|---|---|---|---|
| C1 | У TUI не было носителя | **закрыто** | SPEC §4:58-61, §10:164; PLAN Architecture:29-30, Карточка 4:189-200. Отдельный `foot --app-id` + `no_focus` + per-session IPC. Новые дыры вокруг него — N2 |
| M1 | Фокус/целевое окно не фиксировались | **закрыто** | `FocusGuard` (PLAN:31,49,58), `Sink.deliver(text, target_addr)` (PLAN:32-33), SPEC §4:58, §7:119. Остаточная гонка — N8 |
| M2 | `FINALIZING` блокировал цикл | **закрыто** | `request_finish(deadline)` неблокирующий (PLAN:26-28, 166-167), SPEC §4:75-76, строка таблицы `FINALIZING × toggle` |
| M3 | Не было гейта `SetupComplete` | **закрыто** (с дефектом эффекта) | событие `Ready` (PLAN:27-28,51), порядок в SPEC §4:68-69, Карточка 3:161. Но эффект строки `Ready` противоречит пре-роллу — N1 |
| M4 | Не было таблицы переходов | **закрыто формально** | PLAN:47-59. Хвосты: N1, N4, N5 |
| M5 | Stale-сокет | **закрыто** | SPEC §7:125-126, §8:131-133; PLAN:191, 216 |
| M6 | `wl-copy` демонизируется, блокировка/гонка | **закрыто по сути** | SPEC §4:77-80, §9:155; PLAN:32-33,195-196, 206-207 (spawn без захвата stdio, таймаут, подтверждение владения). Детали — N7, N14 |
| M7 | Инвариант ключа без механизма | **закрыто** | SPEC §4:69-70,81-82; §8:144-145; §10:167; PLAN:160-161,167-168,178-179 (тест маппера) |
| M8 | Автостоп 9 мин не проверялся | **закрыто** | SPEC §8:146-147; PLAN:73, 214; Карточка 4:191 |
| M9 | `mechanical` без файлов/образца | **закрыто** | PLAN:88-90, 96,128,153,187,226 — все карточки `exploratory` |
| m3 (120 с/ping-pong) | Нет 120-секундного inactivity-таймаута | **частично** | SPEC §6:102-103, PLAN:74, 167 — но появилось противоречие с `inactivity → FINALIZING`, см. N5 |
| m4 (бюджет очереди) | Размер очереди не числом | **закрыто** | 20 слотов × 3200 B (SPEC §6:107-108, §7:120; PLAN:72); но backpressure к `WsClient.tx` не замкнут — N6 |
| m2 (`Ring`) | Неверное переиспользование `pkg/audio` | **закрыто** | PLAN:18-20, 140; SPEC §10:170 (обоснованный отказ) |
| m5 (`xdotool` X11) | Scope creep | **закрыто** | Удалён из SPEC (non-goal §5:86 включает X11) и PLAN |
| m6 (Wayland env) | Окружение не объявлено | **частично** | SPEC §3:48-49, PLAN:197-198 (`WAYLAND_DISPLAY`), но нужен ещё `HYPRLAND_INSTANCE_SIGNATURE` и `Restart=` — N9 |
| m1 (snake_case) | Имена полей raw-WS | **закрыто** | Везде camelCase: `interimInputTranscription`, `inputTranscription` (SPEC §4:71-72; PLAN:105-106,163-165) |
| m7 (логи) | Наблюдаемость не описана | **закрыто** | PLAN:72 (`dropped` в journal), 79 (timestamps), 217 |
| m8 (недоверенный текст) | Санитизация транскрипта | **закрыто** | SPEC §4:71-72; PLAN:54, 193, 215 (`tui.TestApp` без escape) |
| m9 (пробелы E1) | Проверки interim/TUI, сокета, автостопа | **закрыто** | PLAN:213-217 (тесты сокет-протокола, interim → `UiBridge`, автостоп, `TestApp`) |

**Итог:** Critical и все Major прошлого отчёта закрыты по существу (не косметикой). Найдены
**два новых Major** в переписанной части (`## Architecture` + таблица переходов) и группа Minor.

---

## 2. Проход 0. Соответствие SPEC (повторно)

Структура плана цела: `Зачем?/Что?/Как?/Как проверить?` у всех карточек, порядок без
блокировок; секция `## Architecture` соответствует ARCH-2 и теперь содержит таблицу
`state × event → next + effect + guard`.

Покрытие критериев SPEC §8:

| # | Критерий | Шаг/проверка | Статус |
|---|---|---|---|
| 1 | `blood check/lint/test` exit 0 | Карточка 1:119, Карточка 4:213 | покрыт |
| 2 | active + сокет 0600 + `SIGKILL` → без `EADDRINUSE` | SPEC §7:125-126; PLAN:191, 216 | покрыт (нужен `Restart=` — N9) |
| 3 | Хоткей → `RECORDING` + TUI `no_focus`, фокус остаётся | PLAN:29-30,49,189-200, 218-219 | покрыт, но момент захвата микрофона противоречив — N1 |
| 4 | Interim в TUI; финал в `target_window`, кириллица | PLAN:163-165, 213-219 | покрыт, но жизненный цикл TUI-процесса не закрыт — N2, отображение документа — N10 |
| 5 | Второй toggle в `FINALIZING` не блокируется/не ломает | PLAN:57, 165-166, 214-215, 219 | покрыт (оговорка о блокировке на время `deliver` — N7) |
| 6 | Нет ключа/микрофона/WS/таймаут → `IDLE`, typed-ошибка в TUI, следующий toggle | PLAN:50,52,56,58-59; Карточка 4:220 | частично: ошибка может не успеть отобразиться — N2; нет строки `FINALIZING × Error` и guard пустого финала — N4 |
| 7 | Нет ключа/URL с `key=` в логах/TUI/ошибках | SPEC §4:81-82, §8:144-145; PLAN:167-168,178-179 | покрыт (автотест появился) |
| 8 | Автостоп на 17 280 000 B, инъектируемый лимит | SPEC §8:146-147; PLAN:73, 191, 214 | покрыт |

Non-goals: соблюдены (`xdotool`/X11 убран, `pkg/ui` и оверлей исключены — §5:86-87).
Новых требований сверх SPEC не добавлено. Дрейф трактовки: SPEC §4:58-61 говорит
«при входе в `RECORDING`» снимает `target_window` и запускает TUI, а §2:21 и таблица
PLAN:49 делают это в `IDLE → CONNECTING` (раньше и правильнее). Формулировку SPEC §4 надо
выровнять (Minor, входит в N1).

---

## 3. Новые находки

### Major

- **[Major] | PLAN.md:51 (строка `CONNECTING × Ready`), PLAN.md:49, 53; SPEC.md:21-24, 58-61 | Эффект `Ready` сам себе противоречит: «слить пре-ролл из очереди» и тут же «`MicSource.open`»** | До `Ready` микрофон не открывается (`IDLE → CONNECTING` его не открывает), значит очередь пуста и сливать нечего; если же микрофон действительно открывается только здесь, то первые слова пользователя (TLS-хендшейк + WS-апгрейд + `setupComplete` — сотни миллисекунд, на плохой сети секунды) теряются, а guard «буфер ≤20 кадров» и вся идея пре-ролла мертвы. При этом SPEC §2:21-22 (сц. 1: «запускает TUI → идёт захват микрофона») и §8:134 требуют захвата с момента toggle; Карточка 2:141-142 (`no_device` → демон в `IDLE`, TUI показывает ошибку) тоже ожидает открытия микрофона до `Ready`. Решение: `MicSource.open` в `IDLE → CONNECTING` после guard'а ключа (рядом с `UiBridge.spawn`; `no_device` → `UiBridge.error` + `Close`, `IDLE`), кадры в `CONNECTING` кладутся в ту же очередь 20 слотов (`dropped++` при переполнении), при `Ready` — `activityStart`, вылить очередь, перейти в `RECORDING`; guard строки `pcm_chunk` «только после `Ready`» переформулировать (в `RECORDING` `Ready` уже был); выровнять SPEC §4:58-61 (снимать `target_window` и спавнить TUI в `IDLE → CONNECTING`, а не «при входе в `RECORDING`»).

- **[Major] | PLAN.md:29-30 (`UiBridge`), PLAN.md:49-52, 58-59; SPEC.md:79-80 | У отдельного TUI-процесса нет контракта подключения/ответа/закрытия — гонки с запуском `foot` и потерянный показ ошибки** | `UiBridge.spawn` асинхронен (`foot` стартует и подключается к per-session IPC за десятки–сотни мс), а соседние эффекты уже пишут в него: `IDLE × toggle без ключа` — «`UiBridge.error(missing_api_key)`, затем `Close`» (PLAN:50), `CONNECTING × Error` — «закрыть WS/TUI, `UiBridge.error`» (PLAN:52), `Final` — «`Sink.deliver`; `UiBridge.close`» (PLAN:58). В результате: (а) `Interim`/документ, пришедшие до attach TUI, теряются; (б) `Error` + немедленный `Close` гоняются со стартом `foot`: окно может не успеть отрисовать ни одного кадра — критерий 6 («показывает typed-ошибку в TUI») и сцены 2–3 не наблюдаемы, а SPEC §4:79-80 явно предписывает закрывать TUI после ошибки; (в) не сказано, что упавший `UiBridge.spawn` (нет `foot`) не валит запись — TUI это индикация, а не условие диктовки (в деградациях Карточки 4:208-211 этого нет); (г) `close` без таймаута и без гарантии, что окно закрылось; per-session сокет не убирается. Решение: `UiBridge.spawn` → ожидание `attach` с таймаутом; при attach TUI получает снапшот (state + текущий текст); очередь исходящих сообщений до attach (bounded); для `Error` — удержание (dwell ≥1.5–2 с или до ack/закрытия пользователем) до `Close`, отдельно для `missing_api_key` и `deliver_error`; при `spawn failure` — деградация без TUI (запись и вставка работают); `close` с таймаутом, удаление per-session сокета. Плюс тесты на attach/dwell и на «ошибка без ключа показывается до закрытия».

### Minor

- **N3 [Minor] | PLAN.md:57, 50 | `ответ busy` не входит в протокол** | По SPEC §7:124-125 ответ — 1 байт состояния (`IDLE|CONNECTING|RECORDING|FINALIZING`). «busy» — не определённый токен: заменить на «ответ = байт `FINALIZING`», либо явно ввести таблицу кодов ответа (и тогда в SPEC §7).
- **N4 [Minor] | PLAN.md:47-59 | Неполные исходы в `FINALIZING`** | Нет строки `FINALIZING × Error` (обрыв WS во время финализации — критерий 6, SPEC §8:141-143) и нет guard'а «финал пустой / `finish_timeout` с пустым буфером → typed-ошибка в TUI, не вставлять» (сц. 3, SPEC §2:28-30: пустой текст не должен попасть в активное окно; без guard'а `Sink.deliver("")` затрёт буфер обмена и нажмёт Ctrl+V в пустоту). Добавить обе строки и эффект для пустого буфера.
- **N5 [Minor] | PLAN.md:53, 55, 74; SPEC.md:102-103 | `inactivity` и keepalive противоречат друг другу, keepalive не определён** | Бюджет требует «keepalive при простое <120 с» (PLAN:74, 167), но строка `RECORDING` переводит событие `inactivity` в `FINALIZING` (PLAN:55) — это два разных решения одной проблемы. И не сказано, *что* слать как keepalive: при `automaticActivityDetection.disabled=true` единственные клиентские сообщения — `realtimeInput` (`audio`/`activityStart`/`activityEnd`), а WS Ping/Pong серверный inactivity-таймер не сбрасывают (Live API reference, раздел close codes). Зафиксировать: keepalive = кадр тишины (3200 B нулей) или иное клиентское сообщение каждые N<120 с при отсутствии PCM; порог `inactivity` → `FINALIZING` — отдельное число M с; либо убрать одно из двух.
- **N6 [Minor] | PLAN.md:51-53, 71-74 | Backpressure не замкнут на исходящий буфер `WsClient`** | `WsClient` (`pkg/http/client/ws_client.blood`) копит исходящие байты в `tx` (`tx_view`/`consume_tx`), лимиты в `WsClientConfig` — только входящие. Если `send_text` звать каждый кадр, не проверяя `tx`, очередь 20 слотов не переполняется, `drop-oldest`/`dropped` не срабатывают, а `tx` растёт до ~23 МБ base64 за 9 минут (бюджет фактически соблюдается только из-за потолка сессии). Указать в контракте: кадр из очереди отдаётся в `send_text`, только когда `tx` пуст/ниже порога, иначе drop-oldest + `dropped++`.
- **N7 [Minor] | PLAN.md:58-59, 32-33 | `Sink.deliver` в effect блокирует poll-цикл** | `deliver` ждёт подтверждения владения буфером и запускает `wtype`; всё это время сокет не обслуживается, а SPEC §8:139-140 требует «второй toggle во время `FINALIZING` не блокируется». Задать жёсткие таймауты подпроцессов (≤1–2 с суммарно) и зафиксировать, что доставка либо событийная в том же цикле, либо её блокировка ограничена таймаутом.
- **N8 [Minor] | PLAN.md:32-33, 58 | `FocusGuard.restore` → `wtype` без подтверждения фокуса (TOCTOU)** | `hyprctl dispatch focuswindow` применяется композитором асинхронно; сразу после него `wtype` может отправить `Ctrl+V` ещё в старое окно. Дождаться `activewindow.address == target_addr` (короткий poll, напр. ≤300 мс); зафиксировать в `Sink`/`FocusGuard` и в ручной проверке Карточки 4.
- **N9 [Minor] | PLAN.md:197-199, 216; SPEC.md:48-49, 156 | Окружение юнита неполное, нет `Restart=`** | `FocusGuard`/`hyprctl` нужен `HYPRLAND_INSTANCE_SIGNATURE` (на машине он есть в `systemctl --user show-environment`, проверено), а не только `WAYLAND_DISPLAY`; задать `Environment=`/`import-environment` для `WAYLAND_DISPLAY`, `HYPRLAND_INSTANCE_SIGNATURE`, `XDG_RUNTIME_DIR`. Критерий 2 («после `SIGKILL` сервис поднимается») требует `Restart=on-failure` (или явно переформулировать, что рестарт ручной).
- **N10 [Minor] | PLAN.md:54; SPEC.md:71-73 | Финальный документ в TUI не обновляется** | Строка `Interim / Final` пишет в `UiBridge.interim` только interim, а накопленный `SMART`-буфер (`inputTranscription`) в TUI не показывается, хотя SPEC §4:71-73 требует отображать и `inputTranscription`. Добавить событие `Document(text)` (обновлять предпросмотр по `inputTranscription`, заменяя текст сессии).
- **N11 [Minor] | PLAN.md:171 | «`prep-roll`» — англ. вставка/опечатка** | Везде «пре-ролл»; заменить.
- **N12 [Minor] | PLAN.md:57 | «`один writers`» — битая англ. вставка в колонке Guard** | Фраза бессмысленна; инвариант «один писатель — демон» уже в ARCH; либо убрать, либо написать «один писатель — демон».
- **N13 [Minor] | SPEC.md:117 | «до `SIGTERM/sigterm cleanup`» — дублирование с англ. вставкой** | Заменить на «до SIGTERM/SIGINT: cleanup сокета/ресурсов».
- **N14 [Minor] | PLAN.md:195-196 | Не выбран режим `wl-copy`** | Установленный `wl-copy` умеет `--paste-once` (отдать один запрос и выйти — снимает вопрос вечного процесса-владельца) и `-f/--foreground`; `--sensitive` уместен для диктовки. Зафиксировать флаг и что прежний буфер обмена не восстанавливается (принятое решение).

---

## 4. Проход E3. Архитектура (design-review.md)

ARCHITECTURE: needs-work

- [x] **Fit/reuse** — PASS. `pkg/audio/core/ring.blood` исключён с верной причиной (`Ring` над `f32`; проверено в исходнике). Переиспользуемые пакеты подтверждены в `anomalyco/blood@dev`: sans-I/O `http.WsClient` (`connect`, `receive`, `send_text`, `tx_view/consume_tx`), `pkg/tui` (`TestApp` для тестов), `std.json`, `std.enc`, `std.sys.Poller`, `std.sys.Unix`, `std.sys.spawn_io` (в `skills/blood/SKILL.md`: «`spawn_io` doesn't wait»). Референсы satella2 (`:29-45`, `:190-325`, `turn-flow.md:73-107`, `voice.py:144-180`) существуют и соответствуют цитатам. Циклов нет: `capture → frame → live_client`, владелец ссылок — `daemon`.
- [ ] **Локальность и seam** — FAIL (частично). Пять seam оправданы реальным адаптером + тестовым fake, deletion test сформулирован для `UiBridge`/`Sink` осмысленно. Но контракт `UiBridge` неполон (attach/ack/dwell/close — N2), а `MicSource` для пре-ролла должен быть открыт в `CONNECTING`, а не в `Ready` (N1).
- [ ] **Контракт, состояние, инварианты** — FAIL (частично). Один писатель и source of truth названы; таблица `state × event → next + effect + guard` появилась; запрещённые состояния перечислены с локализацией guard'ов (PLAN:40-45). Но: строка `Ready` противоречива (N1); отсутствие `FINALIZING × Error` и guard'а пустого финала (N4); `inactivity` vs keepalive (N5); `ответ busy` вне протокола (N3); фокус после restore не подтверждается (N8); `Sink.deliver` в effect блокирует цикл (N7).
- [x] **Тестируемость через интерфейс** — PASS с оговорками. Тесты через `MicSource`/`LiveTranscriber`/`UiBridge`/`FocusGuard`/`Sink` fakes, таблица переходов, сокет-протокол, автостоп на инъектируемом лимите, `tui.TestApp` без escape, тест маппера ошибок (ключа нет). Не хватает тестов на attach/dwell TUI (N2) и пустой финал (N4) — добавить.
- [x] **Точка расширения, альтернативы, revisit** — PASS. `Sink` как точка расширения, «почему не X» для `WsConn`, `?key=`, TUI в демоне, оверлея, `xdotool`, `Ring`; `Revisit` наблюдаемы (включая «Hyprland IPC сменил формат»).
- [x] **Бюджет, проверки, mechanical** — PASS (с оговоркой N6). Числа объявлены: 20×3200 B, 17 280 000 B, 45 с, ≤120 с, одна Live-сессия; все карточки `exploratory` (образцов в новом проекте нет — обосновано PLAN:88-90); команды `blood check/lint/test`, `blood map --sig`, `skills/blood/SKILL.md` существуют. Оговорка: механизм drop-oldest не работает без гейта на `WsClient.tx` (N6).
- [x] **Docs/ADR delta** — PASS. `README.md`, `ARCHITECTURE.md`, `docs/adr/0001-alsa-and-raw-ws.md` (альтернатива `?key=`, неаудированный TLS, `Revisit when`), строка в `Projects/INDEX.md` (секция «🔧 CLI, утилиты и десктоп» существует, `INDEX.md:53`).

**Вердикт по архитектуре:** требует доработки (точечно: N1, N2; остальное — до кода).

---

## 5. Проверка языка

Случайные иноязычные вставки/битые фразы: **3 штуки** — PLAN.md:57 «`один writers`»,
PLAN.md:171 «`prep-roll`», SPEC.md:117 «`SIGTERM/sigterm cleanup`». Остальной латинский текст —
технические термины/идентификаторы (`toggle`, `interim`, `setupComplete`, `wl-copy`,
`no_focus`, `env`), не опечатки. Имена полей протокола теперь camelCase везде
(`SPEC.md:71-72`, `PLAN.md:105-106, 163-165`) — проверено по Live API reference.

---

## 6. Что исправить до кода

1. **N1**: `MicSource.open` перенести в `IDLE → CONNECTING` (после guard'а ключа), кадры
   в `CONNECTING` — в ту же очередь 20 слотов; на `Ready` — `activityStart` + выливка
   очереди; переформулировать guard `pcm_chunk`; выровнять SPEC §4:58-61 с §2:21-22.
2. **N2**: дописать контракт `UiBridge`: ожидание `attach` (таймаут) и снапшот при attach,
   очередь сообщений до attach, dwell для `Error` до `Close`, деградация при отказе
   `spawn` (без TUI), `close` с таймаутом и удалением сокета; тесты на это.
3. **N3–N10**: закрыть мелкие дыры таблицы (ответ вместо `busy`, `FINALIZING × Error`,
   пустой финал, keepalive/inactivity, `tx`-гейт, таймауты `deliver`, подтверждение
   фокуса, окружение юнита + `Restart=`, отображение документа в TUI).
4. **N11–N14**: убрать три языковые ошибки, выбрать режим `wl-copy` (`--paste-once`).

После закрытия N1–N2 повторная сверка E3 — один проход; остальные Minor не блокируют
`ARCHITECTURE: ready`, но должны попасть в план или Карточки 3–4.
