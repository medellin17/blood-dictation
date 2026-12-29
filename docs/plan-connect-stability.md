# План: стабильность подключения Blood dictation

Дата: 2026-12-29. Статус: план (исправлен после двух ревью), код не менялся.
Источник: журнал 29.12 11:56–11:57, код `src/main.blood`, `src/daemon.blood`,
`src/live.blood`, отчёт `.context/plan-review-report.md`.

Статусы: `ПОДТВЕРЖДЕНО` — проверено по коду/журналу; `ГИПОТЕЗА` — не проверено.

## Решения пользователя

- Делаем **пункт 1** (ошибки/диагностика/неблокирующий warm).
- Делаем **пункт 3** (авто-retry в CONNECTING на свежем сокете).
- Пункт 2 — вариант **C**: повторный CTRL+SPACE в `CONNECTING`
  **перезапускает подключение** на свежем сокете. Отмена — только ✕ OSD /
  `--cancel`.
- `SPEC.md` и `PLAN.md` не редактируются (инвариант 8). Этот файл — план
  follow-up задачи; после реализации обновляются `ARCHITECTURE.md`,
  `docs/wire-contract.md`, `knowledge/bugs.md`, `SYSTEM_INVARIANTS.md`.

## Architecture

- **Fit/reuse:** сессия — `daemon_session` (`src/main.blood:452`), транспорт —
  `daemon_establish` (:349), состояния/эффекты — `daemon.blood` (`daemon_next`
  :103, `daemon_handle` :267, `daemon_connecting_effects` :334), Live-протокол —
  `LiveTranscriber` (`src/live.blood`: `start` :261, `feed` :523, `eof` :538,
  `poll_event` :590). Новых модулей/зависимостей нет.
- **Границы:** `daemon.blood` остаётся sans-I/O (кроме `Random/Clock`); сеть и
  сокет — только в `main.blood`. `LiveTranscriber` остаётся sans-I/O и получает
  `restart` (общий с `start` билдер nonce/upgrade, сохраняет `ChunkQueue`).
- **Состояние/инварианты (каноническая таблица):**
  - `Idle + Toggle → Connecting` (сброс `retries_left = MAX_CONNECT_RETRIES = 1`).
  - `Connecting + Toggle → Connecting` — **перезапуск попытки** (вариант C).
  - `Connecting + Cancel → Idle` — отмена.
  - `Connecting + RetryableFailure(err) → Connecting` — авто-retry,
    `retries_left -= 1`.
  - `Connecting + Failed(err) → Idle` и `Connecting + FailedTerminal(err) → Idle`
    — терминально (эффект: error в OSD + mic/target/OSD cleanup).
  - `Connecting + ConnectTimeout → Idle` — терминально.
  - `Recording/Finalizing + Failed` → Idle без retry.
  Единственный писатель состояния — `Daemon`. Для `daemon_handle(.Failed(e))`
  в `Connecting` выбор делает чистая `daemon_retry_decision(e, retries_left)`:
  `Retry` → обработать `.RetryableFailure(e)` (таблица), иначе `.Failed(e)`.
  `FailedTerminal(e)` — отдельное событие, **в обход** retry-решения, для
  отказов, которые нельзя ретраить (например, отказ
  `LiveTranscriber.restart`). Override состояния в эффектах запрещён.
- **Guard `restart`:** `LiveTranscriber.restart` вызывается только когда
  **daemon-состояние = `Connecting`** (Ready ещё не доставлен в daemon).
  `LivePhase` при этом может быть `.Done` (после close 1007/EOF) или
  `.Recording` с ещё не обработанным pending `Ready`; `restart` сбрасывает
  `phase = .Connecting` и очищает `pending` (включая невыданный `Ready`),
  `doc/unknown/finalized/finish_pending/finish_deadline_ns/scratch/json/
  sent_pcm_bytes`, ставит новый `WsClient`/upgrade; `ChunkQueue` и `dropped`
  сохраняются. Если daemon уже в `Recording` — retry/restart не вызывается.
- **Контракт попытки (attempt) и внешнего цикла:**
  `daemon_session` = внешний цикл + `daemon_session_attempt(...) ->
  AttemptEnd { Restart, Idle, Signaled }`.
  - Ресурсы попытки локальны и создаются/закрываются в ней: `sock`
    (`defer close`), `poller`, регистрации listen/signal/ALSA, `alsa_fd`,
    `rbuf`, `mbuf`, `last_pcm`, `saw_interim`, `mic_chunks`, `t_toggle`,
    `t_attempt`. Микрофон (`d.mic`), target и OSD живут вне попытки.
  - `warm: Option<http.Socket>` передаётся только в первую попытку, при
    `Restart` не переиспользуется.
  - Внешний цикл (единый порядок, `sock` создаётся здесь и передаётся в
    `attempt` через `move`, владеет им `attempt` с `defer close`; ошибка
    установления обрабатывается только в шаге A):
    ```
    attempt_no = 0; warm_opt = warm; pending_establish_err = None
    loop:
      A. if pending_establish_err == Some(err):
             pending_establish_err = None
             outcome = handle_connect_failure(d, err)  // ровно один вызов/лог
             if outcome == Terminal: break
             attempt_no += 1                          // Retry
      B. if attempt_no > 0:
             match LiveTranscriber.restart(d.live):
               Some(err) => daemon_handle(.FailedTerminal(Transport));
                            log event=error ...; break  // без retry
               None => ()
      C. transport = if attempt_no == 0: daemon_acquire_transport(warm_opt)
                     else: daemon_acquire_transport(None) // fresh, warm_hit=false
         if transport is None: pending_establish_err = Some(Transport); continue
         log perf stage=transport warm_hit=... dt_ms=...
      D. end = daemon_session_attempt(..., move sock, attempt_no)
         // attempt пишет upgrade, логирует establish/attempt_ms и владеет sock
         match end:
           Restart => attempt_no += 1; continue
           Idle | Signaled => break
    ```
    После выхода — общий cleanup (mic/OSD/poller попытки уже закрыт).
  - Внутри `attempt`: после любого `daemon_handle`/ошибки проверять
    `restart_gen`. Если сменился — выставить `restart_requested = true`, **не
    прерывая обработку остальных событий текущего батча** (нужен сигнал/
    отмена в том же батче). После батча приоритет:
    `Signaled` → `Idle` (если состояние стало Idle) → `Restart`. До probe и
    шага TX управление не доходит. `defer close(sock)` закрывает старый сокет
    до шага B/следующего establish.
  - Ошибка внутри `attempt` из `feed/eof/poll_event` и `!wok` идёт через тот
    же `handle_connect_failure` (ровно один раз) и при `Retry` возвращает
    `AttemptEnd.Restart`; в `handle_connect_failure` из шага A — только
    ошибка establish.
- **Логи (единый владелец — `main.blood`):**
  - `handle_connect_failure(d, err) -> Outcome { Retry, Terminal }`:
    читает и санитайзит `reason` из `LiveTranscriber.close_reason` **до**
    restart, вызывает `daemon_handle(.Failed(err))`; если состояние осталось
    `Connecting` и `restart_gen` вырос — `Retry`: пишет
    `event=retry attempt=1 code=${code or 0} reason=${sanitized}`; иначе
    `Terminal`: `event=error <msg>` + для `Closed` `code=${code}
    reason=${sanitized}` (одна строка, один раз). `reason` при пустом
    значении — `"-"`.
  - `event=restart trigger=toggle reason=<sanitized>` — при Toggle в
    `Connecting` (после `daemon_handle`, до внешнего restart).
  - `event=error` — только терминальный путь (включая `FailedTerminal`,
    `ConnectTimeout`, ошибки вне Connecting). При retry `event=error` не
    пишется. Второй 1007 → одна терминальная строка
    `event=error WebSocket закрыт кодом 1007 reason=...`.
  - `perf stage=... total_ms=` — от исходного `t_toggle`, `attempt_ms=` — от
    `t_attempt` новой попытки; `attempt=0,1,...`.
  - `perf stage=transport warm_hit=true|false dt_ms=...` — пишется на каждую
    попытку; `warm_hit=true` только при успешном probe тёплого сокета.
  - `close reason`: санитайзер `log_sanitize_reason(s, key)`: только печатный
    ASCII (0x20–0x7E), обрезка до 200 байт по границе символа; редакция URL
    (`http://`, `https://`, `wss://` до пробела/кавычки), подстрок `key=`,
    `?key=`, `x-goog-api-key`, `auth_token`; точное значение
    `GEMINI_API_KEY` вырезается по совпадению (ключ параметром, не логируется).
    Unit-тест на `"bye key=SECRET https://x?key=Y\n"` и битый UTF-8.
- **Блокирующий establish — принятое ограничение:** `daemon_establish`
  остаётся блокирующим (P2 отдельно), в т.ч. при Restart/retry. Отмена/новый
  toggle/сигнал в это окно обрабатываются после завершения establish; TLS
  ограничен дедлайном 15 с, TCP — системным таймаутом. Проверка: `--cancel`
  во время restart-establish даёт тихий IDLE без вставки и утечек fd;
  SIGTERM завершает демон после establish. Пересмотр — при неприемлемой
  задержке отмены.
- **Revisit:** если 1007 повторится на свежем сокете/станет регулярным —
  пересмотреть retry-классификацию 1007. Если `hotkey→Ready` на warm-пути
  стабильно >450 мс — вернуться к P2. При серии >2 рестартов пре-ролл 2 с
  может переполняться (`dropped` растёт) — принятый предел очереди.
- **Бюджет/проверки:** `blood check && blood lint && blood test && blood build
  -o blood_dictation`; arch-линтеров сложности нет →
  `manual review: src/main.blood, src/daemon.blood, src/live.blood` по
  границам выше.
- **Docs/ADR delta:** `ARCHITECTURE.md` (CONNECTING/restart/retry/отложенный
  warm), `docs/wire-contract.md` (retry/логи с источниками),
  `knowledge/bugs.md`, `SYSTEM_INVARIANTS.md` (инвариант 10 + новый проверяемый
  пункт про restart/retry), `docs/perf-baseline.md`. ADR не нужен.

## Карточка 1. Проброс ошибок, close reason и санитайзер логов

Type: exploratory
Files: `src/main.blood`, `src/daemon.blood`, `src/live.blood`, `src/live_tests.blood`, `src/daemon_tests.blood`, `src/main_tests.blood`

### 1. Зачем?
`_eerr`/`_ferr` из `LiveTranscriber.eof/feed` (`src/main.blood:598-605`)
теряются — протокольная ошибка не доходит до `daemon_handle(.Failed)` и
сессия висит до таймаута. `ConnectTimeout` не логируется, а
`LiveError.Closed { code }` теряет `reason` — причина 1007 не видна.

### 2. Что?
- `LiveTranscriber`: поле `last_close_reason: str`, доступ
  `close_reason(t) -> str`; заполняется в `live_handle_closed` для
  `Clean(Status { code, reason })`, очищается в `start`/`restart`.
  `LiveError` не меняется (остаётся `Copy`).
- `main.blood`: результат `feed`/`eof` при `Some(err)` → `handle_connect_failure`
  (в Connecting) или терминальный `Failed`; `ConnectTimeout` → журнал
  `event=error <msg>`; при терминальном `Closed` — журнал с кодом и
  `reason=${log_sanitize_reason(reason, key)}` (reason читается до restart).
- Чистая функция `log_sanitize_reason(s: str, key: str) -> str` в
  `src/main.blood` (экспорт для тестов), тесты в `main_tests.blood`.

### 3. Как проверить?
`blood test`: `feed` с битым кадром → `fail LiveError`; `close_reason`
заполнен/очищен; санитайзер на враждебной строке (`key=`, URL, `\n`, >200 B,
битый UTF-8); второй 1007 → терминальная одна строка `event=error ... code=1007
reason=...` (санитизировано). Живой null-sink: при ошибке в журнале
`event=error` один раз; `grep key= journal` пуст.

### 4. Зависимости и деградация
Нет внешних. Пустой/нечитаемый reason → логируется только код. Откат —
убрать reason из логов, проброс ошибок оставить.

## Карточка 2. Отложенный прогрев warm и честный лог

Type: exploratory
Files: `src/main.blood`, `src/daemon.blood` (только если нужен helper), `src/daemon_tests.blood`, `src/main_tests.blood`

### 1. Зачем?
`daemon_warm_maintain` (`src/main.blood:207-212`) синхронно после каждой
сессии блокирует poll-цикл на ~200–300 мс; нажатия копятся, `warm=true`
врёт (это «был Some», а не «использован»).

### 2. Что?
- Константа `IDLE_WARM_DELAY_NS = 300_000_000`. После сессии:
  `warm = None`, `warm_next_ns = now + IDLE_WARM_DELAY_NS`. В IDLE
  `daemon_warm_maintain` вызывается только при `now >= warm_next_ns`.
  Toggle раньше срока обрабатывается сразу: попытка идёт без warm
  (`warm_hit=false`).
- `daemon_acquire_transport` возвращает `(Option<http.Socket>, bool warm_hit)`;
  `warm_hit=true` только при успешном probe тёплого сокета. Лог:
  `perf stage=transport warm_hit=${warm_hit} dt_ms=...`.
- При старте демона прогрев остаётся немедленным (`warm_next_ns=0`,
  `warm=None`); отложенность касается только периода после сессии.
- Первый toggle после ошибки/сессии в пределах 300 мс: холодный путь
  (~550–650 мс) — принятый компромисс; warm-hit путь остаётся ≤450 мс.
- Ошибка fresh establish → `handle_connect_failure(Transport)` (с учётом retry
  Карточки 4).

### 3. Как проверить?
Unit на решение «пора прогревать»/`warm_hit` (если вынесено). Живой null-sink:
после завершения сессии toggle через <300 мс → `warm_hit=false`; после паузы
>300 мс → `warm_hit=true`; после рестарта демона первый toggle использует warm.

### 4. Зависимости и деградация
Зависит от Карточек 3–4. Деградация только по задержке первого toggle после
сессии (холодный TLS). Откат — вернуть немедленный прогрев.

## Карточка 3. Вариант C: Toggle в CONNECTING перезапускает подключение

Type: exploratory
Files: `src/main.blood`, `src/daemon.blood`, `src/live.blood`, `src/daemon_tests.blood`, `src/live_tests.blood`, `src/main_tests.blood`

### 1. Зачем?
Сейчас `Connecting + Toggle → Idle` (`src/daemon.blood:114`): повторный
хоткей молча отменяет подключение. Нужно перезапускать попытку на свежем
сокете, сохраняя микрофон, target, OSD и пре-ролл.

### 2. Что?
- Канонический переход: `daemon_next(.Connecting, .Toggle) = .Connecting`.
  Эффект `daemon_connecting_effects(.Toggle)`: микрофон/target/OSD не трогать;
  `connect_deadline_ns = now + CONNECT_TIMEOUT_S`; `restart_gen += 1`.
  `LiveTranscriber.restart` здесь не вызывается. `Cancel` → `Idle` с закрытием
  микрофона/OSD. Обновить комментарий `DaemonError.Cancelled`, тест
  `daemon_tests.blood:21` и упоминания в `ARCHITECTURE.md`.
- `LiveTranscriber.restart(mut t) -> Option<LiveError>` и контракт/guard — см.
  Architecture; общий билдер с `start`.
- `daemon_session` → внешний цикл + `daemon_session_attempt` по контракту
  Architecture (включая приоритет сигнала в батче и логирование каждых
  попыток `transport/establish/attempt_ms`).
- `daemon_serve_toggle` при Toggle в Connecting отвечает байтом `1`
  (`CONNECTING`), лог `toggle state=CONNECTING`; `--cancel` отвечает `0`.
- Журнал: `event=restart trigger=toggle reason=<sanitized>` до внешнего
  restart (reason старого close, если был).
- Ограничение: пре-ролл 20 слотов/2 с; серия быстрых рестартов может
  переполнить очередь (drop-oldest), `dropped` растёт — зафиксировать в доках.

### 3. Как проверить?
- Unit `daemon_tests`: `Connecting+Toggle → Connecting`, deadline продлён,
  mic/OSD не закрываются, target сохраняется; `Cancel` → Idle; байт ответа
  `daemon_serve_toggle` для Toggle в Connecting `== 1`, для Cancel `== 0`.
- Unit `live_tests`: `restart` сохраняет содержимое `ChunkQueue` и `dropped`,
  очищает `pending/doc/unknown/finalized/finish_*`, даёт новый upgrade/nonce;
  работает из `.Done` (после close) и из `.Recording` с pending `Ready`;
  failure-путь (`Random`/connect) возвращает ошибку и не портит очередь.
- Unit `main_tests`: после смены `restart_gen` attempt возвращает `Restart`
  до TX; **сигнал в том же батче (токен 2 после токена 1) важнее Restart**;
  `--cancel` в том же батче после Toggle даёт `Idle`; санитайзер `reason`.
- `blood check` (линейность), `blood build`.
- Живой null-sink: toggle → второй toggle в CONNECTING → журнал
  `event=restart`, `event=retry` (если был close), новая попытка с
  `warm_hit=false` и `attempt=1`, `event=ready`, `final`; OSD не получает
  `E`/`C` и не мигает IDLE; `--cancel` после Restart и после retry — тихий
  IDLE, пустой буфер, OSD закрыт, микрофон закрыт; стресс 5–10 toggle подряд —
  `/proc/<pid>/fd` не растёт, `dropped` в пределах 2 с очереди, SIGTERM во
  время restart-establish завершает демон.

### 4. Зависимости и деградация
Зависит от Карточки 1. Риск: линейность сокета/порядок TX — закрыт
контрактом attempt. Откат — вернуть `.Connecting + .Toggle → .Idle` и прямой
выход из attempt.

## Карточка 4. Авто-retry в CONNECTING на свежем сокете

Type: exploratory
Files: `src/main.blood`, `src/daemon.blood`, `src/main_tests.blood`, `src/daemon_tests.blood`

### 1. Зачем?
29.12 первый запуск упал с close 1007 через 2.3 с после upgrade
(`ПОДТВЕРЖДЕНО` журнал). Тот же setup на следующей попытке через ~0.3 с прошёл
(`ПОДТВЕРЖДЕНО` журнал: 11:56:35 `event=ready`); причина самого 1007 — не
известна (`ГИПОТЕЗА`: сбой сервера/протухший warm, reason появится после
Карточки 1). Нужен однократный автоматический retry на свежем сокете.

### 2. Что?
- Константа `MAX_CONNECT_RETRIES = 1`; поле `Daemon.retries_left`, сброс в
  `1` только на `Idle + Toggle` (новая сессия), не сбрасывается Toggle в
  `Connecting` и не тратится на пользовательский Restart сам по себе.
- Чистая `daemon_retry_decision(err: DaemonError, retries_left: u64) ->
  RetryDecision { Retry, Fail }`: `Retry` только при `retries_left > 0` и
  `err` из allowlist:
  - `Closed { code }` с `code ∈ {1007, 1011, 1015}` (1007 — намеренно, по
    живому кейсу выше; при повторном 1007 — терминальная ошибка + reason в
    журнале; при регулярном повторении пересмотреть);
  - `Disconnected`, `Transport`.
  Не ретраятся: `MalformedServer`, `ConnectTimeout`, `Closed 1008` и прочие
  коды (1000/1002/1005 и т.д.), ошибки микрофона, любые ошибки вне
  `Connecting`.
- `daemon_handle(.Failed(e))` в `Connecting`: если
  `daemon_retry_decision == Retry` → обработать `.RetryableFailure(e)` (таблица:
  → `Connecting`; эффект: `retries_left -= 1`, deadline, `restart_gen += 1`,
  mic/target/OSD без изменений, `LiveTranscriber` не трогать); иначе
  `.Failed(e)` → Idle терминально. Вне `Connecting` `.RetryableFailure` не
  используется.
- `main.blood`: все ошибки Connecting (`feed/eof`, `poll_event`, `!wok`,
  ошибка establish) идут через единый `handle_connect_failure`: `Retry` —
  без `UiBridge.error/close`, лог `event=retry attempt=1 reason=<sanitized>`,
  внешний цикл делает `LiveTranscriber.restart` → свежий `daemon_establish` →
  новый upgrade в новый сокет; `Terminal` — `UiBridge.error`+`event=error`
  один раз → Idle.
- `LiveTranscriber.restart` fail → `daemon_handle(.FailedTerminal(Transport))`
  в обход `daemon_retry_decision` (терминально, без рекурсивного retry),
  `event=error`, Idle.
- Ошибка fresh establish в цикле retry/restart классифицируется как
  `Failed(Transport)` в Connecting и идёт через `handle_connect_failure`
  (тратит оставшийся retry; повторный отказ → терминально).

### 3. Как проверить?
- Unit `daemon_tests`: `daemon_retry_decision` (1007/1011/1015/Disconnected/
  Transport → Retry при 1, Fail при 0; 1008/1000/1005/MalformedServer/
  ConnectTimeout/mic → Fail); `daemon_next(.Connecting, .RetryableFailure(_))
  = Connecting`, `daemon_next(.Connecting, .FailedTerminal(_)) = Idle`;
  `handle` уменьшает `retries_left`, не трогает OSD/mic; второй transient →
  Idle + error; сброс на новом Toggle из Idle; в Recording/Finalizing retry
  не срабатывает; `FailedTerminal` не ретраится даже при `retries_left=1`.
- Unit `live_tests`/`daemon_tests` на реальный путь: close 1007 через
  `feed` переводит LivePhase в `.Done`, daemon остаётся `Connecting`, retry
  → `restart` из `.Done` проходит, очередь/`dropped` сохранены, новый upgrade
  отличается; аналогично `feed`-ошибка при pending `Ready` (LivePhase
  `.Recording`, daemon `Connecting`).
- Детерминированная инъекция transient-ошибки в тесте (fake/скриптованный
  WS-сервер или seam-хук): старый сокет закрыт, новый upgrade уходит только в
  новый сокет, `UiBridge.error/close` не вызывались, `event=error` не писался,
  `event=retry` записан один раз, `event=restart` не писался; повторный 1007 —
  один `event=error` с `code=1007`/санитизированным `reason`; ошибка establish
  обрабатывается ровно один раз (нет двойного `event=retry`).
- `blood check && blood lint && blood test && blood build`.
- Живой null-sink: нормальная сессия; при реальном 1007/обрыве — `event=retry`
  и `event=ready` без ошибки в OSD (или после второго сбоя — `event=error`).

### 4. Зависимости и деградация
Зависит от Карточек 1 и 3 (общий `restart_gen`/`LiveTranscriber.restart`).
Внешняя зависимость — Gemini API: две неудачи → `Failed` в OSD, демон жив.
Откат — `MAX_CONNECT_RETRIES = 0`.

## Карточка 5. Документация и живая приёмка

Type: exploratory
Files: `ARCHITECTURE.md`, `docs/wire-contract.md`, `knowledge/bugs.md`, `SYSTEM_INVARIANTS.md`, `docs/perf-baseline.md`

### 1. Зачем?
Меняются поведение CONNECTING, warm-цикл и диагностика — факты нужно
зафиксировать с источниками.

### 2. Что?
- `ARCHITECTURE.md`: поток CONNECTING (Toggle=restart, retry×1, отложенный
  warm, логи reason/retry), обновить «Известные ограничения».
- `docs/wire-contract.md`: факт retry, allowlist кодов, формат логов, источник.
- `knowledge/bugs.md`: запись 2026-12-29 «первый запуск 1007 / второе
  подключение не подключается»: симптом → корень (потерянные feed/eof,
  блокирующий warm, Toggle в CONNECTING отменял, нет retry) → фикс.
- `SYSTEM_INVARIANTS.md`: инвариант 10 — «после сессии warm прогревается
  отложенно 300 мс; retry/restart используют только свежий сокет»; новый
  пункт 11 — «restart/retry только при daemon-state CONNECTING (Ready не
  доставлен), ChunkQueue сохраняется, retries_left ≤1 и сбрасывается на новом
  Toggle из Idle, FailedTerminal не ретраится, close reason проходит
  санитайзер (нет `key=`/URL)»; обновить проверки.
- `docs/perf-baseline.md`: новый лог `warm_hit`/`attempt`, фактические замеры
  hotkey→Ready (warm-hit ≤450 мс; холодный первый после сессии ~550–650 мс).

### 3. Как проверить?
`git diff -- SPEC.md PLAN.md` пуст; `blood check && blood lint && blood test
&& blood build -o blood_dictation` зелёные; живой null-sink прогон с возвратом
`pactl set-default-source alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback`;
в журнале нет `key=`, есть `event=ready`, `event=final`, `deliver paste_sent`;
`systemctl --user is-active blood-dictation` active.

### 4. Зависимости и деградация
После Карточек 1–4. Реальный микрофон в тишине не гонять; рестарт сервиса —
после подтверждения пользователя.

## Порядок и общий gate

Карточка 1 → 3 → 4 → 2 → 5.
Gate: `blood check && blood lint && blood test && blood build -o blood_dictation`.

## Предстартовая проверка

- **Сбой на проде:** transient → retry×1 на свежем сокете → при повторе
  ошибка в OSD, демон жив; следующий Toggle работает; отказ restart —
  терминально.
- **Нагрузка ×10:** рестарты ограничены действиями пользователя/retry=1;
  очередь 2 с drop-oldest; fd не текут.
- **Параллельные запросы:** один демон, один активный `WsClient`/сокет;
  старый закрывается до установки нового.
- **Другие вызывающие:** `--cancel`/✕ — отмена; `--toggle` в CONNECTING
  отвечает `CONNECTING`; API daemon без сокета видит тот же переход.
- **Наблюдаемость:** `event=restart/retry/error`, `warm_hit`, `reason`
  (санитизирован) в журнале; ключ/URL не логируются; ошибка не дублируется.
- **Атака:** `reason` — allowlist ASCII + редакция + лимит; не попадает в UI.
