# Card1-report: Инструментарий Blood и контракт raw-WS

> Карточка 1 PLAN.md. Дата: 2026-12-26. Исполнитель: агент-исполнитель.
> Статусы: `ПОДТВЕРЖДЕНО` (запущено/прочитано лично), `ГИПОТЕЗА`, `ОПРОВЕРГНУТО`.

## 1. Что сделано

1. **Blood v0.0.23 установлен** официальным `install.sh`
   (`https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.sh`)
   в `~/.blood/toolchains/v0.0.23`; SHA-256 сверяется внутри install.sh
   fail-closed из GitHub Release (`SHA256SUMS.txt`, `download_asset` на
   строке 568 install.sh) до распаковки. `blood --version` →
   `blood 0.0.23 (#304e45c1, store vintage #ce5d0f30)` — ПОДТВЕРЖДЕНО.
   Бинарник: `~/.blood/bin/blood`; в `~/.local/bin/blood` shim нет, PATH надо
   расширять `export PATH="$HOME/.blood/bin:$PATH"` (или полный путь в юните).
2. **Каркас пакета**: `package.blood` (deps `http`, `tui`, `audio` + grants
   `schedule`/`tls`/`tls.io`/`terminal`, `ffi` c `snd_pcm_open`/`snd_pcm_close`
   и `Link { libs: ["asound"] }`), `package.lock` (12 verified dependencies,
   тег `v0.0.23@f3fc22cb`), `src/contract.blood` (константы + `setup_frame_json`),
   `src/contract_tests.blood` (2 smoke-теста), `src/alsa.blood` (extern service
   `Alsa`: open/close), `src/alsa_tests.blood` (smoke `snd_pcm_open`).
   `blood check && blood lint && blood test` → exit 0 — ПОДТВЕРЖДЕНО.
3. **Контракт** записан в `docs/wire-contract.md`: реальные сигнатуры Blood
   (из `blood map --sig` v0.0.23-стора + исходники) и camelCase-поля Live API
   (официальный reference), каждый факт со ссылкой.
4. **Smoke-тесты пройдены** (см. таблицу ниже), включая
   `snd_pcm_open("default", SND_PCM_STREAM_CAPTURE, 0) == 0` — ПОДТВЕРЖДЕНО.

## 2. Созданные файлы

| Файл | Назначение |
|---|---|
| `package.blood` | манифест: deps http/tui/audio, grants, ffi (alsa) |
| `package.lock` | пин 12 зависимостей на `v0.0.23@f3fc22cb` |
| `src/contract.blood` | константы протокола + сборка setup-кадра (чистая) |
| `src/contract_tests.blood` | smoke: поля setup-кадра; офлайн-провязка WsClient |
| `src/alsa.blood` | extern service `Alsa` (snd_pcm_open/snd_pcm_close) |
| `src/alsa_tests.blood` | smoke: snd_pcm_open("default", CAPTURE, 0) == 0 |
| `docs/wire-contract.md` | контракт raw-WS + сигнатуры Blood + smoke-итог |
| `.context/card1-report.md` | этот отчёт |

Не менялись: `SPEC.md`, `PLAN.md`, `.context/plan-review-report*.md`,
`Project-Systems/satella2` (read-only), `vibecoding-memory/`,
`Project-Systems/satella2-memory/`. Коммитов и пушей нет.

## 3. Проверка → команда → результат

| Проверка | Команда | Результат |
|---|---|---|
| Установка Blood | `sh install.sh --version 0.0.23` | exit 0; `Installed blood 0.0.23 to /home/medellin17/.blood/toolchains/v0.0.23` — ПОДТВЕРЖДЕНО |
| Версия | `blood --version` | `blood 0.0.23 (#304e45c1, store vintage #ce5d0f30)`, exit 0 — ПОДТВЕРЖДЕНО |
| Зависимости | `blood pkg lock` | `pkg: 12 verified dependencies`, exit 0 — ПОДТВЕРЖДЕНО |
| Каркас: check | `blood check` | `ok: check`, exit 0 — ПОДТВЕРЖДЕНО |
| Каркас: lint | `blood lint` | `ok: 0 lint findings`, exit 0 — ПОДТВЕРЖДЕНО |
| Каркас: test | `blood test` | `executed=2 passed=3 failed=0 refused=0 cached=1`, exit 0 — ПОДТВЕРЖДЕНО |
| Итого одной командой | `blood --version && blood check && blood lint && blood test` | `OVERALL_EXIT=0` — ПОДТВЕРЖДЕНО |
| Setup-кадр (без сети) | `blood test src/contract_tests.blood` | passed, exit 0 — ПОДТВЕРЖДЕНО |
| WsClient offline | тот же прогон | `extra_headers` → upgrade-запрос → синтетический 101 → `WsEvent.Opened`/`Open` → `send_text_into` → маскированный text-кадр; exit 0 — ПОДТВЕРЖДЕНО |
| extern service ALSA | `blood test src/alsa_tests.blood` | `snd_pcm_open("default", CAPTURE, 0) == 0`, `snd_pcm_close(handle) == 0`; executed=1 passed=1, exit 0 — ПОДТВЕРЖДЕНО |
| Сигнатуры Blood | `blood map --sig 'http.WsClient.*'`, `'http.Socket.*'`, `'http.Tls.*'`, `'http.WsConn.*'`, `'std.sys.Poll.*'`, `'std.sys.Unix.*'`, `'std.sys.spawn_io'`, `'std.sys.Net.*'`, `'tls.io.Stream.*'`, `'tls.io.Handshake.*'` | выводы сверены с исходниками и внесены в `docs/wire-contract.md` §6 — ПОДТВЕРЖДЕНО |
| Доки Live API | webfetch `ai.google.dev/api/live`, `.../live-api/get-started-websocket`, `.../live-api/live-transcribe`, `.../live-api`, `.../api-key`, `aistudio.google.com/api-reference` | поля/порядок/заголовок/120 с/10 мин подтверждены — ПОДТВЕРЖДЕНО |

## 4. ГИПОТЕЗЫ: закрыто / открыто

### Закрыто (ПОДТВЕРЖДЕНО)

1. **Гипотеза 3 (extern service к libasound.so.2 без C-обёртки).**
   `src/alsa.blood` + `src/alsa_tests.blood`: `snd_pcm_open` через
   `extern service` + `ffi.symbols` + `Link { libs: ["asound"] }` скомпилированы
   и выполнены; rc == 0, затем `snd_pcm_close` rc == 0.
2. **Гипотеза 2 (camelCase-поля, порядок, заголовок, inactivity).**
   Все поля сверены с официальным reference (`docs/wire-contract.md` §2-§5):
   `setup` (первое и единственное первое сообщение, `model` обязателен,
   `models/{model}`), `setupComplete` (пустой), `realtimeInput.audio`
   (`Blob { data: base64, mimeType: "audio/pcm;rate=16000" }`),
   `activityStart`/`activityEnd` (только при `automaticActivityDetection.disabled`),
   `serverContent.interimInputTranscription` и `serverContent.inputTranscription`
   (`BidiGenerateContentTranscription { text, languageCode }`),
   `generationComplete`/`turnComplete`; порядок setup → setupComplete →
   activityStart → PCM → activityEnd; inactivity 120 с → close 1008 (409 ABORTED)
   без GoAway, WS Ping/Pong не сбрасывают; лимит сессии 10 минут.
   `x-goog-api-key`: документирован в Gemini API reference (заголовок для всего
   API включая WS-базу), официальный .NET SDK ставит его на WebSocket Live,
   `WsClient.connect` принимает `extra_headers` (подтверждено сигнатурой и
   офлайн-тестом). Сетевая проверка с моделью — Карточка 3 (живых запросов
   в этой карточке не было).
3. **Составляющие гипотезы 1 (один poll-цикл).**
   `WsClient` — pure sans-I/O (receive/tx_view/consume_tx/has_pending_reply/
   encode_next_reply/on_eof); `pkg/tls/io` — неблокирующий (`Flow.Blocked`),
   fd наружу через `Stream.borrow_fd`/`Handshake.borrow_fd` → `BorrowedFd`;
   `std.sys.Poll` регистрирует любой fd (i32/BorrowedFd) с токеном,
   `wait_timers` — таймеры в той же очереди; `std.sys.Unix.listen/accept`,
   `std.sys.Net.set_nonblocking` — Unix/TLS-фды. Ограничение: `http.Socket`
   заводит собственный Poller на каждый сокет, `WsConn` структурно линеен —
   путь один: sans-I/O `WsClient` + `tls.io` напрямую (как в SPEC/PLAN).
   Офлайн-провязка WsClient доказана тестом.

### Открыто (остаточные ГИПОТЕЗЫ/проверки)

| Пункт | Статус | Где закрывается |
|---|---|---|
| Живое принятие `x-goog-api-key` сервером с `gemini-transcribe-live-1` | ГИПОТЕЗА (документы + SDK за; сети не проверяли) | Карточка 3 (живой smoke) |
| Сборка одного poll-цикла с реальными ALSA-fd, TLS-хендшейксом и таймерами | составляющие подтверждены; живая сборка не выполнялась | Карточка 4 |
| `snd_pcm_poll_descriptors`/`snd_pcm_set_params` 16 kHz s16le mono на ALSA `default` (PipeWire/pulse) | заголовки есть; поведение устройства открыто | Карточка 2 |
| `wl-copy`/`wtype`/Hyprland IPC из `systemd --user` | открыто (отчёт №3, допущения 4-5) | Карточка 4 |

Опровергнутых гипотез нет. Стоп-правило «WsClient + pkg/tls/io не собираются
в один poll-цикл» не сработало: составляющие собираются (раздел 4 выше).

## 5. Что не сделано и почему

- **Живые запросы к Gemini** — по ограничению карточки (ключ не запрашивался,
  в файлы не вставлялся, в логи не попадал; `GEMINI_API_KEY` не использовался).
- **Карточки 2-5** — не начинались (по инструкции): `src/mic.blood` полный
  ALSA-сервис (set_params/readi/poll_descriptors/strerror), `src/live.blood`,
  демон/TUI/доставка, docs/ADR. В `src/alsa.blood` намеренно только open/close —
  минимальный smoke, Карточка 2 расширит сервис.
- **`main`/`entry` в `package.blood`** — каркас библиотечный; точка входа
  демона появится в Карточке 4.
- **Депозиторий `audio`** — объявлен по требованию карточки, в коде Карточки 1
  не используется (lint чист); практическое применение — Карточка 2+.
- **SPEC.md/PLAN.md** — не менялись (по ограничению); остаточные `[Minor]`
  пункты отчёта №3 (раздел 4) не вносились — они для Карточек 3-4.
- **Коммиты/пуши** — нет (не git-репозиторий, по ограничению).

## 6. Отклонения от плана (с причиной)

1. **Установлен системный `clang` 23.1.5** (pacman, sudo без пароля).
   Причина: Blood v0.0.23 требует Clang 16+ для нативного движка тестов —
   пробный прогон `blood test` (образец `blood new` в `/tmp/opencode/bn`) дал
   `refused=2: could not start clang … Blood requires Clang 16+`. Без
   компилятора ни один тест не выполняется, карточка не может быть закрыта.
   Это системная зависимость, не Blood-пакет.
   Первичный `pacman -S clang` упал на 404 зеркала omarchy; после `pacman -Syy`
   установился.
2. **Временные файлы** только в `/tmp/opencode`: `blood-install/` (install.sh,
   SHA256SUMS.txt), `blood-src/` (sparse-клон dev `ce7b7a9` для чтения
   исходников), `maps/` (выводы `blood map`), `bn/` (образец `blood new`).
3. **`~/.local/bin/blood` не создавался** — install.sh ставит shim в
   `~/.blood/bin`; PATH-расширение зафиксировано в отчёте (важно для systemd-юнита
   Карточки 4: `ExecStart=` должен использовать полный путь или PATH).

## 7. Ключевые находки для Карточек 2-4

- `std.sys.Unix.listen` **не делает unlink**: существующий путь → `EADDRINUSE`;
  stale-unlink перед bind — ответственность демона (SPEC §7 подтверждён).
  Для прав 0600 — `listen_with_mode(path, backlog, mode)` (exact POSIX bits,
  независим от umask).
- Nonce для WS: `std.sys.Random.bytes(16)` (`Random.Live` = getentropy);
  в офлайн-тестах — фиксированный nonce RFC 6455 §1.3.
- `WsClientConfig` по умолчанию: frame 1 MiB, message 4 MiB, header 16 KiB,
  `auto_pong: true` — для наших keepalive-кадров Ping не нужен, нужен text-кадр тишины.
- `WsError.BadHeader { why }` не несёт URL (утечки ключа через него нет),
  `BadUrl { url }` несёт — ещё одна причина заголовка вместо `?key=`.
- Таймеры в том же poll-цикле: `std.sys.Poll.wait_timers` + `std.sys.TimerHeap`.
- `blood test` кэширует (после правок docs кэш тестов не инвалидировался —
  `cached=1`); для приёмки Карточек 3-4 прогонять после каждой правки кода.