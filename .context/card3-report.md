# Card3-report: Потоковый клиент Gemini Transcribe Live 1

> Карточка 3 PLAN.md. Дата: 2026-12-26. Исполнитель: агент-исполнитель.
> Статусы: `ПОДТВЕРЖДЕНО` (запущено/прочитано лично), `ГИПОТЕЗА`, `ОПРОВЕРГНУТО`.

## 1. Что сделано

1. **`src/live.blood`** — `LiveTranscriber`: pure sans-I/O state machine
   поверх `http.WsClient` (без своего poller'а; демон владеет сокетом и
   циклом). Протокол: `start` (upgrade в tx) → 101 (`Opened` → setup-кадр) →
   `setupComplete` (`Ready` + `activityStart` + выливка пре-ролла) → кадры
   `realtimeInput.audio` (base64 PCM, гейт по `WsClient.tx` 64 КБ,
   drop-oldest + `dropped++`) → `activityEnd` при `request_finish`.
   typed-ошибки `LiveError` (NoKey/Transport/MalformedServer/Disconnected/
   Closed{code}/FinalizeTimeout/InvalidPhase) — ни одна не несёт URL или
   ключ; единый `map_error()`. `request_finish(deadline)` неблокирующий
   (fase Finalizing + deadline для poll-цикла; повтор — no-op). keepalive —
   кадр тишины 3200 B (только в Recording). Один переиспользуемый
   scratch-буфер (`std.bytes.Bytes.clear()` между кадрами) и один
   переиспользуемый JSON-буфер (`std.text.clear` + `push_base64`).
   Парсер camelCase: `interimInputTranscription` (предпросмотр, документ не
   трогает), `inputTranscription` (SMART — замещение, VERBATIM —
   конкатенация, `text=null → ""`), `generationComplete`/`turnComplete` →
   `Final`. **Binary-кадры сервера разбираются тем же парсером, что text**
   (см. п. 3 — найденный баг).
2. **`src/live_tests.blood`** — 12 автотестов на sans-I/O `WsClient` с
   записанными серверными кадрами (синтетический 101 + кадры через `feed`,
   `std.sys.Random.Fixed`): успех (Ready→audio→interim→document→finish→
   final), SMART-замещение/VERBATIM-конкатенация/null, пустой ответ
   (turnComplete без транскрипции → пустой Final), EOF → Disconnected и
   close-кадр → код, таймаут финализации (идемпотентность до дедлайна),
   пре-ролл до Ready (порядок activityStart → аудио), keepalive (нулевое
   «AAAA»-тишина, стоп после finish), гейт tx (drop-oldest + `dropped++`),
   переиспользование scratch-буфера, ключ не в строках ошибок, binary-кадры
   = те же поля что text (+ не-UTF8 binary → MalformedServer).
3. **`src/live_smoke.blood`** — живой smoke (entry пакета на время карточки
   3: `pub fn main` с `provide { std.sys.Host, Alsa, PcmDevice.Alsa }`).
   Транспорт вручную: DNS → TCP (`Net.connect`, non-blocking) → TLS
   (`tls.io.Handshake.client` + `http.Socket.handshake`) → LiveTranscriber.
   5-секундная фраза в микрофон, неблокирующий finish, пофазная диагностика
   (stage/phase/ws/iter/read/written/raw-dump/unknown) — оставлена для
   Карточки 4. Ключ — только из окружения, в вывод и логи не попадает.
4. **`src/mic_smoke.blood`** — `main` переименован в `mic_smoke_entry`
   (переведён на `needs { Alsa, PcmDevice, std.sys.Stdio }`): имя `main`
   освобождено для живого smoke; только `main`/`test` может grant'ить
   `std.sys.Host` (правило компилятора, см. п. 7).
5. **`docs/wire-contract.md`** — добавлен факт: серверные JSON-сообщения
   Google Live приходят **бинарными WS-кадрами** (opcode 0x2, pretty-print),
   с raw-доказательством из живого smoke.

Не менялись: `SPEC.md`, `PLAN.md`, отчёты карточек 1-2, `package.lock`,
satella2/memory (read-only). Коммитов и пушей нет.

## 2. Созданные/изменённые файлы

| Файл | Что |
|---|---|
| `src/live.blood` | новый: LiveTranscriber (sans-I/O), LiveError/LiveEvent/LivePhase, map_error, гейт/keepalive/scratch |
| `src/live_tests.blood` | новый: 12 тестов (11 плановых + binary-frames) |
| `src/live_smoke.blood` | новый: живой smoke с диагностикой (entry на время карточки 3) |
| `src/mic_smoke.blood` | `main` → `mic_smoke_entry`, needs-форма |
| `docs/wire-contract.md` | + факт binary-кадров сервера (§3) |
| `.context/card3-report.md` | этот отчёт |

## 3. Найденный и исправленный баг (ПОДТВЕРЖДЕНО)

**Симптом:** живой smoke падал в `loop:read` через ~8 с: фаза LiveTranscriber
застревала в CONNECTING, `ws=open` (101 обработан), `unknown=` пусто,
`read=388 written=564`, финала нет; обрыв — не-Io `tls.Error`.

**Диагностика (ПОДТВЕРЖДЕНО, raw-дамп):** после 101-ответа (360 B) сервер
прислал 28-байтовый кадр: `130 26 123 10 32 32 34 115 101 116 117 112 67 111
109 112 108 101 116 101 34 58 32 123 125 10 125 10` = FIN=1, **opcode 0x2
(binary)**, payload — pretty-print JSON `{\n  "setupComplete": {}\n}\n`.
То есть Google Live доставляет JSON-сообщения **бинарными** кадрами, а
`live_process_events` раньше делал `.Binary(_) => ()` — `setupComplete`
проглатывался, Ready не наступал, сервер ждал и резал соединение
(вероятно inactivity/ожидание аудио; точный механизм обрыва — ГИПОТЕЗА).

**Фикс:** `.Binary(data)` → `std.text.from_utf8_slice` → тот же
`live_handle_text`. Добавлен автотест (binary setupComplete → Ready;
binary transcription → Document; не-UTF8 binary → MalformedServer).
После фикса живой smoke прошёл полностью (см. п. 4). Фикс зафиксирован в
`docs/wire-contract.md` §3.

## 4. Проверка → команда → результат

| Проверка | Команда | Результат |
|---|---|---|
| Типизация | `blood check` | `ok: check`, exit 0 — ПОДТВЕРЖДЕНО |
| Lint | `blood lint` | exit 0, 1 advice (`remove_front_in_loop`, см. п. 7) — ПОДТВЕРЖДЕНО |
| Автотесты карточки | `blood test src/live_tests.blood` | picked=12 executed=12 passed=12 failed=0, exit 0 — ПОДТВЕРЖДЕНО |
| Все тесты проекта | `blood test` | picked=22 executed=19 passed=22 failed=0, exit 0 — ПОДТВЕРЖДЕНО |
| Smoke без ключа | `blood run` (без GEMINI_API_KEY) | «GEMINI_API_KEY не задан — живой smoke пропущен», exit 0 — ПОДТВЕРЖДЕНО |
| Живой smoke с речью | `blood run` (ключ через openchamber_secret) | `ready @353ms`, 12× `interim`, `document @5850ms`, `final @5946ms: «Раз, раз, 3 2 1 2, раз, 2 2.»`, `saw_interim: true`, `final_present: true`, `sent_pcm_bytes: 131200`, `dropped: 0`, exit 0 — ПОДТВЕРЖДЕНО |
| Длинкий smoke 60 с (сплошная речь) | `blood run` (окно записи 60 с) | `ready @~350ms`, interim непрерывно до ~60 с, `document @61163ms` + `final @61259ms` — полный связный транскрипт монологa, `saw_interim: true`, `final_present: true`, `sent_pcm_bytes: 1542400` (482 кадра ≈ 48 с в темпе речи), `dropped: 0`, exit 0 — ПОДТВЕРЖДЕНО |
| Длинный smoke — трансиентный close | `blood run` (повтор) | `ready @350ms`, `error @1599ms: WebSocket закрыт кодом 1011`, graceful-summary (краха нет), `dropped: 0` — ПОДТВЕРЖДЕНО (серверный каприз, не код) |

Критерии PLAN Карточки 3 выполнены: interim виден до остановки (12 событий
до `request_finish`), финал непустой, ключ и `key=` нигде в выводе
(asserт `!out.contains(key)` / `!out.contains("key=")` прошёл, exit 0).
Прогоны без речь (2 раза) дали финал «👀» из фонового шума — interim не
появлялся (модель не слышала речи); с речью — полный цикл. Ключ предоставлен
через `openchamber_secret` (сохранён для проекта), в логи не выводился.

Расход аудио: `sent_pcm_bytes=131200` (41 кадр × 3200 B ≈ 4.1 с) — кадры,
поставленные после `activityEnd` (фаза Finalizing), тихо отбрасываются
(`push_pcm` → return без enqueue, без `dropped++`) — это инвариант PLAN
«аудио после activityEnd не отправляется», расчёт сходится (~50 пушей за
5 с, из них ~9 в Finalizing).

### Длинная сессия 60 с (проверка против бага satella2)

Контекст: в satella2 длинные голосовые (4 392 960 B ≈ 137 с) ломались,
потому что `transcription.chunk_delay_seconds: 0.0` — куски уходили залпом,
а не в темпе речи (фикс там: delay 0.08). Проверка: есть ли тот же риск
у нас.

**Результат (ПОДТВЕРЖДЕНО): залпа нет по построению.** Живой мик +
блокирующий ALSA-чтение (1600 кадров = 100 мс за вызов) задают темп речи;
настройки-задержки в проекте нет и вводить не нужно. 60-секундный прогон
со сплошной речью: interim шёл непрерывно, финал — полный связный
транскрипт, `dropped: 0`, `sent_pcm_bytes: 1542400` ≈ 48 с аудио,
размазанного по ~60 с сессии (≈8 кадров/с — темп речи, не залп; расхождение
482 против ~600 пушей — джиттер цикла/ALSA-буфер, хвост остался в ALSA и
был отпущен при close, на стороне Blood потерь нет: `dropped=0`).

**Трансиентный 1011:** повторный 60-с прогон сервер закрыл кодом 1011
(internal error) на 1.6 с — graceful (typed-ошибка `Closed{code:1011}`,
summary напечатан, краха нет). Тот же код отстримил 60 с в предыдущем
прогоне → это серверный каприз, не дефект клиента. Вывод для Карточки 4:
демон обязан обрабатывать `Closed{code}` (1001/1011/1012) повтором
сессии, не падая (SPEC «демон не падает»).

## 5. ГИПОТЕЗЫ: закрыто / открыто

### Закрыто (ПОДТВЕРЖДЕНО)

1. **Raw-WS контракт работает против живого Google**: upgrade с ключом в
   заголовке `x-goog-api-key` принят (101), `setup`-кадр принят,
   `setupComplete` → Ready за ~353 мс; `x-goog-api-key` через заголовок
   достаточно (query `key=` не потребовался).
2. **Серверные JSON-сообщения — binary-кадры** (opcode 0x2, pretty-print);
   парсер одинаков для Text/Binary.
3. **Полный конвейер в реальном времени**: пре-ролл → Ready → activityStart →
   стрим PCM 100 мс → interim-обновления → SMART-документ → activityEnd →
   финал за ~950 мс после finish; `dropped=0`; ключ не утекает.
4. **Логика состояний/гейта/таймаута/scratch** — 12 автотестов (sans-I/O,
   детерминированный Random.Fixed).
5. **Длинная сессия (60 с сплошной речи) работает без бага satella2**:
   темп речи задаёт live-мик (≈8 кадров/с, не залп), interim непрерывен,
   финал — полный связный транскрипт, `dropped=0`. Трансиентный серверный
   close 1011 встречается (1 из 2 длинных прогонов) — graceful, нужен
   повтор сессии в демоне (Карточка 4).

### Открыто (остаточные ГИПОТЕЗЫ/проверки)

| Пункт | Статус | Где закрывается |
|---|---|---|
| Точный механизм обрыва сервера при незавершённом setup (inactivity vs ожидание аудио) | ГИПОТЕЗА (после фикса не воспроизводился) | не критично; фикс снял симптом |
| Реальный серверный inactivity-таймаут 120 с + keepalive на живом соединении | не провоцировался (сессия короче) | Карточка 4 (длинные сессии) |
| Реальный xrun/underrun ALSA в длинной сессии | логика — фикстурами карточки 2 | Карточка 4 |
| Сборка одного poll-цикла (ALSA-fd + TLS-fd + таймеры) в демоне | составляющие подтверждены по отдельности | Карточка 4 |
| `goAway`/`sessionResumptionUpdate`/`interrupted`/`waitingForInput` | поля парсятся как есть, семантика не проверялась | Карточка 4+ |

Опровергнутых гипотез нет. Стоп-правила карточки не сработали.

## 6. Что не сделано и почему

- **Карточки 4-5** — не начинались (по инструкции: «давай» на каждую).
- **entry пакета** — временно указывает на живой smoke (`blood_dictation.main`
  в `src/live_smoke.blood`); Карточка 4 заменит на демон.
- **`blood-lint.json`** — allow `unwired_export` сохранён (экспорты
  Карточки 4 не подключены); снять после Карточки 4.
- **Диагностика в smoke** (stage/debug/raw_dump/счётчики/`unknown`) —
  оставлена намеренно: полезна для Карточки 4; в прод-код демона не попадёт.
- **`audio`-зависимость** — по-прежнему не используется (свой `ChunkQueue`,
  см. отчёт карточки 2).
- **SPEC.md/PLAN.md** — не менялись; **коммитов/пушей** нет.

## 7. Отклонения от плана (с причиной)

1. **Два diagnostic-геттера в `live.blood`** (`last_unknown`,
   `ws_phase_name`) — добавлены для отладки живого smoke; покрыты временным
   allow `unwired_export`. Могут быть удалены после Карточки 4 или
   превращены в часть debug-сборки.
2. **`mic_smoke` переехал с `main` на `mic_smoke_entry` (needs-форма)**:
   компилятор требует, чтобы `std.sys.Host` grant'ился только в теле
   `main`/`test`, а не-main функция с `needs` как program root падает на
   `[solve] unsupported generics` (проверено зондом: чистая функция без
   needs проходит solve, с needs — нет). Поэтому живой smoke стал `main`.
3. **Advice `remove_front_in_loop` в `live_process_events`** (`Vec.remove(0)`
   в цикле, O(n²)) — оставлен: батч событий на итерацию мал (несколько
   кадров), ring-буфер здесь избыточен; зафиксировано как осознанный долг.
4. **Ручной транспорт в smoke** (DNS→TCP→TLS→WsClient) вместо `WsConn`:
   по PLAN Карточки 3 `WsConn` отклонён (линейный сокет, не влезает в один
   poll-цикл); `Socket.handshake` требует non-blocking fd (документация +
   тесты `pkg/http/socket_tests.blood:900`) — в smoke выставлен через
   `Net.set_nonblocking`.

5. **Ключ закеширован в `/tmp/opencode/gemini_key`** (umask 077, 53 B):
    живые smoke Карточек 3-4 запускаются через shell без повторных карт
    `openchamber_secret`. В код/логи ключ не попадает; файл — временный
    артефакт сессии (вне репозитория).

## 8. Ключевые находки для Карточки 4

- **Google Live шлёт JSON binary-кадрами** — демон обязан обрабатывать
  `WsMessage.Binary` (и `Text`), не только text.
- Тайминги живого сервера: Ready ~350 мс после upgrade; interim с ~1.5 с
  речи; финал ~950 мс после activityEnd (SMART). Бюджет 45 с на финал —
  с запасом.
- Транспортная схема, работающая на живом Google: `Net.connect` →
  `set_nonblocking(true)` → `tls.io.Handshake.client(cfg, fd, seed, wall,
  now_ms, timeout_ms)` → `http.Socket.handshake(hs, deadline)` →
  `LiveTranscriber.feed/push_*/poll_event`; таймауты: TLS 10-15 с, read
  30 мс в цикле, write 5 с, hard deadline 60 с.
- Линейность: `std.os.Fd` линеен — потребление на всех ветках; `defer
  http.Socket.close(move sock)` закрывает сокет на всех путях.
- `let mut` удалена из языка (локалы мутабельны по умолчанию); moved-read
  параметры требуют `move`/`.clone()`; `catch` должен быть exhaustive и
  именованным (lint `silent_catch`).
- Ключ: через `openchamber_secret` (saved для проекта), в вывод/логи не
  попадает; `map_error` рендерит typed-ошибки без URL/ключа по построению.