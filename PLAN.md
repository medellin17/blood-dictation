# PLAN: Системная голосовая диктовка на Blood по хоткею

> Task: 2026-12-26-blood-dictation
> Status: active
> SPEC: [SPEC.md](SPEC.md)
> Architecture: ARCH-2

## Architecture (ARCH-2)

- **Fit:** новый небольшой проект, переиспользуется стандартный слой Blood, а не код
  сателлы (другой язык). Референс для протокола и таймингов:
  `Project-Systems/satella2/satella/agent/gemini_live_transcribe.py:29-45` (модель,
  16 kHz s16le mono, 100 мс, 9 мин), `:190-325` (`LiveConnectConfig`, receiver до
  sender, `activity_start`/`activity_end`, SMART vs VERBATIM, финализация 45 с),
  `Project-Systems/satella2/docs/architecture/turn-flow.md:73-107`. Переиспользуемые
  пакеты Blood: `pkg/http/client/ws_client.blood` (sans-I/O `WsClient`), `pkg/tui`
  (в отдельном процессе), `std.json`, `std.enc`, `std.sys.Poller`, `std.sys.Unix`,
  `std.sys.spawn_io`. `pkg/audio/core/ring.blood` **не** используется: его `Ring`
  работаёт с `f32`-сэмплами, а конвейер — байтовые кадры `s16le` по 3200 B; своя
  байтовая очередь дешевле конвертации. Новых циклов зависимостей нет:
  `capture → frame → live_client` однонаправленно, `daemon` владеет всеми ссылками.

- **Границы и контракт:** пять seam:
  1. `MicSource` — `next_chunk() -> [u8]` (3200 B) + `poll_fd()`, ошибки `no_device |
     pcm_error | underrun`; открывается в `IDLE → CONNECTING`, чтобы не терять
     первые слова во время TLS/WS-хендшейка;
  2. `LiveTranscriber` — `start(config)` / `push_pcm(chunk)` / `poll_event()` /
     `request_finish(deadline)` (неблокирующий!) + событие `Ready` после
     `BidiGenerateContentSetupComplete`, затем `Interim(str) | Document(str) |
     Final(str) | Error(Typed)`; кадр отдаётся в `send_text` только когда
     `WsClient.tx` ниже порога, иначе drop-oldest + `dropped++`; keepalive —
     кадр тишины 3200 B нулей при паузе PCM (WS Ping/Pong таймер inactivity
     не сбрасывают); сборка кадра (base64 → JSON → WS-фрейм) идёт в один
     переиспользуемый scratch-буфер на сессию, без аллокаций в горячем цикле;
  3. `UiBridge` — отдельный TUI-процесс (`foot --app-id=blood-dictation-tui`,
     windowrule `no_focus`), per-session IPC: `Interim | Document | Error | Close`.
     Контракт жизненного цикла: `spawn` → ожидание `attach` с таймаутом → при
     attach передаётся снапшот (состояние + текущий текст); сообщения до attach
     складываются в bounded-очередь; `Error` держит окно (dwell ≥2 с или до ack)
     перед `Close`; `close` с таймаутом и `unlink` per-session сокета; отказ
     `spawn` (нет `foot`) — деградация без TUI, запись и вставка работают;
     перерисовка экрана троттлится (не чаще 10 Гц, только при изменении текста);
  4. `FocusGuard` — Hyprland IPC: `capture_target() -> addr`, `restore(addr)` с
     подтверждением `activewindow.address == addr` (короткий poll ≤300 мс);
  5. `Sink` — `deliver(text, target_addr)`: `wl-copy --paste-once --sensitive`
     через stdin (без захвата stdout/stderr, с таймаутом) → подтверждение владения
     буфером → `FocusGuard.restore` → `wtype -M ctrl v`. Суммарный таймаут
     доставки ≤2 с; прежний буфер обмена не восстанавливается (принятое решение).
     `Sink` событийный в том же poll-цикле, не блокирует обслуживание сокета.
  Внешний контракт — Unix-сокет `$XDG_RUNTIME_DIR/blood-dictation.sock` (0600):
  1 байт toggle → 1 байт состояния (`IDLE|CONNECTING|RECORDING|FINALIZING`).
  Deletion test: `Sink` и `UiBridge` не pass-through над TUI — `UiBridge` решает
  процесс и IPC, `Sink` решает доставку в текстовом виде; удаление любого из них
  ломает сценарий 1, а не просто меняет рендер.

- **Состояние и инварианты:** единственный писатель — демон; клиент `--toggle`
  stateless. Запрещённые состояния: две активные Live-сессии; отправка аудио до
  `Ready` или после `activityEnd`; вставка до получения финала или при пустом
  финале; запись без ключа; перехват фокуса TUI-окном. Guard'ы живут в `daemon`
  (таблица переходов), в `LiveTranscriber` (порядок
  `setup → Ready → activityStart → audio`, гейт по `WsClient.tx`) и в `Sink`
  (проверка `target_window` и подтверждение фокуса перед `Ctrl+V`).

  | Состояние | Событие | Следующее | Effect | Guard |
  |---|---|---|---|---|
  | `IDLE` | `toggle` | `CONNECTING` | `FocusGuard.capture_target`; `UiBridge.spawn` (attach неблокирующий ≤500 мс); `MicSource.open`; `LiveTranscriber.start` | `GEMINI_API_KEY` есть; нет активной сессии; `no_device` → `UiBridge.error` (dwell) + `Close`, `IDLE` |
  | `IDLE` | `toggle` без ключа | `IDLE` | `UiBridge.spawn` + `attach` → `UiBridge.error(missing_api_key)` → dwell ≥2 с → `Close` | микрофон не открывается |
  | `CONNECTING` | `pcm_chunk` | `CONNECTING` | enqueue пре-ролла (20 слотов, drop-oldest + `dropped++`) | очередь ≤20 кадров; отправки в WS ещё нет |
  | `CONNECTING` | `Ready` (setupComplete) | `RECORDING` | `activityStart`; вылить пре-ролл по одному кадру при `WsClient.tx` ниже порога | `Ready` был; отправлено байт < 17 280 000 |
  | `CONNECTING` | `toggle` / `Error` / `timeout` (10 с) | `IDLE` | закрыть WS/ALSA, `UiBridge.error` + dwell + `Close` | — |
  | `RECORDING` | `pcm_chunk` | `RECORDING` | enqueue (20 слотов) → `send_text`, только если `tx` ниже порога; иначе drop-oldest + `dropped++` | `Ready` был; отправлено байт < 17 280 000 |
  | `RECORDING` | `keepalive_timer` (пауза PCM) | `RECORDING` | отправить кадр тишины 3200 B нулей | таймер <120 с (каждые N с), WS Ping/Pong не считается |
  | `RECORDING` | `Interim` / `Document` | `RECORDING` | `UiBridge.interim` (предпросмотр) / `UiBridge.document` (замещение текста сессии) | `text = null → ""`; санитизация управляющих символов |
  | `RECORDING` | `toggle` / `limit_reached` | `FINALIZING` | `activityEnd`; `request_finish(45s)`; закрыть ALSA | неблокирующе |
  | `RECORDING` | `Error` (микрофон/WS) | `IDLE` | закрыть ресурсы, `UiBridge.error` + dwell + `Close`, не вставлять | — |
  | `FINALIZING` | `toggle` | `FINALIZING` | ответ = байт `FINALIZING` (не `busy`), новой сессии нет | один писатель — демон |
  | `FINALIZING` | `Error` (обрыв WS / `deliver_error`) | `IDLE` | `UiBridge.error` + dwell + `Close`; текст не вставляется | при `deliver_error` текст уже в `wl-copy` |
  | `FINALIZING` | `Final` / `finish_timeout` с непустым буфером | `IDLE` | событийный `Sink.deliver` (при таймауте — последний `inputTranscription`), затем `UiBridge.close` | `target_window` существует и фокус подтверждён; иначе ошибка в TUI, текст остаётся в буфере обмена |
  | `FINALIZING` | `finish_timeout` с пустым буфером | `IDLE` | `UiBridge.error(empty_transcript)` + dwell + `Close`, не вставлять | guard «не вставлять пустой текст» |

- **Развитие:** ближайшее изменение — флаг `--mode VERBATIM` и ротация сессий
  >9 минут; локализуется в `LiveTranscriber` и таблице переходов без правки
  `MicSource` и `UiBridge`. Второй кандидат — persistent WSS между нажатиями
  хоткея (снимает DNS/TLS/WS-handshake с пути «хоткей → Ready»; требует
  соблюдения 10-мин лимита сессии, 120-с inactivity и сброса `SMART`-контекста
  между записями) — не входит в v1, оценивается после замера hotkey→Ready.
  Точка расширения — `Sink` (второй потребитель появится при сохранении
  расшифровки в файл). Альтернативы: `WsConn.connect` отклонён из-за
  структурной линейности; TUI внутри демона — нет TTY у `systemd --user`; оверлей
  layer-shell — тяжёлый Wayland-FFI; `?key=` в URL — утечка через `WsError.BadUrl`.
- **Revisit:** появился второй адаптер ввода (не ALSA) или второй потребитель текста;
  TLS Blood прошёл аудит или заменён на OpenSSL; понадобилась непрерывная диктовка
  >9 минут; задержка микрофон → interim вышла за целевой бюджет (замеряется логами);
  API `gemini-transcribe-live-1` изменил raw-WS контракт; Hyprland IPC сменил формат.
- **Бюджет и проверки:** 16 kHz × 2 B × 100 мс = 3200 B/кадр (~42 КБ/с base64),
  очередь 20 кадров (2 с) + гейт на `WsClient.tx` (порог 64 КБ) с drop-oldest и
  счётчиком `dropped` в journal, потолок сессии 17 280 000 B PCM (5400 кадров,
  включая кадры тишины keepalive — лимит по отправленным байтам, не по wall-clock)
  с инъектируемым лимитом в тесте, таймаут `CONNECTING` 10 с, таймаут финализации
  45 с, keepalive кадром тишины каждые 60 с при паузе PCM (<120 с inactivity
  сервера), таймаут доставки ≤2 с, не более одной Live-сессии. Локальный GPU
  не используется (весь инференс удалённый, `pkg/ui` не входит в v1); RAM
  демона ограничен очередью 64 КБ + `tx` 64 КБ + текстовым буфером, без
  хранения полного PCM и без интерпретатора.
  Протокол замера нагрузки (после первого работающего среза, до любых
  оптимизационных выводов): 10-секундная фраза + 60 с ожидания в `IDLE`,
  снять `systemctl --user show blood-dictation -p MemoryCurrent`, CPU через
  `pidstat`/`top -b -n 1 -p <pid>`, `dropped` и таймстемпы из journal (p50/p95
  `hotkey→Ready`, `hotkey→первый interim`, `стоп→вставка`); записать baseline
  в `docs/perf-baseline.md` и сравнить с тем же сценарием на Python-конвейере
  сателлы. Порогов пока нет — сначала замер, потом решения.
  Проверки: `blood check`, `blood lint`, `blood test` (`skills/blood/SKILL.md`),
  unit-тесты `WsClient` + парсера ответов + маппера ошибок + машины состояний +
  сокет-протокола + автостопа + attach/dwell `UiBridge` + пустого финала; smoke:
  `systemctl --user status blood-dictation`, `SIGKILL` → рестарт без `EADDRINUSE`,
  `wl-copy`/`wtype` в живой сессии Hyprland, замер задержки по timestamps в journal.
- **Docs/ADR delta:** `README.md` (установка, хоткей, `EnvironmentFile=`,
  windowrule Hyprland), `ARCHITECTURE.md` (seam, владелец состояния, отдельный
  TUI-процесс), `docs/adr/0001-alsa-and-raw-ws.md` (ALSA FFI, raw
  `BidiGenerateContent`, риск неаудированного TLS), строка в `Projects/INDEX.md`
  после первого работающего среза.

## Порядок карточек

Все карточки — `exploratory`: новый проект, образцов `Files:` в нём нет, точные
сигнатуры Blood и raw-WS контракт проверяются в Карточке 1. Ни одна карточка не
начинается до подтверждения SPEC.md.

---

### Карточка 1. Инструментарий Blood и контракт raw-WS

- **Type:** `exploratory`
- **Зачем?** В SPEC зафиксированы `ГИПОТЕЗЫ`: точные поля raw-WS JSON и возможность
  собрать один poll-цикл для ALSA, WSS и Unix-сокета. Пока они не проверены,
  остальные карточки опираются на догадки.
- **Что?** Установить Blood `v0.0.23` (официальный `install.sh`, сверка
  `SHA256SUMS.txt`), проверить `blood --version`, `blood check`/`lint`/`test` на пустом
  пакете; по `blood map --sig 'http.*'` и `docs/guide/ffi.md` перечислить реальные
  сигнатуры `WsClient`/`Socket`/`http.Tls`/`std.sys.Poller`/`std.sys.Unix`/
  `std.sys.spawn_io` и `extern service`; сверить с [Live API reference](https://ai.google.dev/api/live)
  camelCase-поля (`setup`, `realtimeInput`, `serverContent.interimInputTranscription`,
  `serverContent.inputTranscription`, `generationComplete`, `turnComplete`,
  `BidiGenerateContentSetupComplete`), порядок `setup → setupComplete → activityStart`,
  заголовок `x-goog-api-key` и inactivity 120 с. Записать найденное в
  `docs/wire-contract.md`.
- **Как?** `package.blood` с зависимостями `http`, `tui`; smoke-тест сборки кадра
  `setup` без сети и smoke `extern service` к `snd_pcm_open` из `libasound.so.2`.
- **Альтернативы:** `WsConn.connect` проще, но структурно-linear и не даёт одного
  poll-цикла; `google-genai` в Blood отсутствует и не нужен.
- **Зависимости и деградация:** внешние — GitHub Releases Blood,
  `/usr/include/alsa/asoundlib.h`, доки Gemini Live. Нет Blood или нет сети → hard
  fail с отчётом, код не начинается. Откат: удалить `~/.blood` и
  `docs/wire-contract.md`.
- **Как проверить?**
  - `blood --version` → `0.0.23`; `blood check && blood lint && blood test` → exit 0.
  - `docs/wire-contract.md` содержит реальные сигнатуры и JSON-поля со ссылками;
    ни одной непроверенной `ГИПОТЕЗЫ` по протоколу и poll-циклу.
  - smoke `extern service`: `snd_pcm_open("default", ..., CAPTURE, 0)` → 0.

---

### Карточка 2. Захват микрофона через ALSA FFI

- **Type:** `exploratory`
- **Зачем?** убрать `ffmpeg`/`arecord` и получить 16 kHz s16le mono напрямую.
- **Что?** `src/mic.blood`: `extern service Alsa { snd_pcm_open, snd_pcm_set_params,
  snd_pcm_readi, snd_pcm_poll_descriptors, snd_pcm_close, snd_pcm_prepare,
  snd_strerror }` с `ffi.symbols` и `Link { libs: ["asound"] }`. `MicSource` открывает
  `default` (`SND_PCM_STREAM_CAPTURE`, `16000 Hz`, `SND_PCM_FORMAT_S16_LE`, 1 канал),
  отдаёт 3200-байтовые куски и `poll_fd()`. Типизированные ошибки `no_device |
  pcm_error | underrun`; при `underrun` — `snd_pcm_prepare` и продолжение, не падение.
  Своя байтовая bounded-очередь 20 × 3200 B с drop-oldest и счётчиком `dropped`.
- **Как?** Один модуль + `src/mic_tests.blood` на фикстурном провайдере (реальный
  ALSA в автотестах не используется).
- **Альтернативы:** `arecord` через `std.sys.Process.run` — лишний процесс;
  `pkg/audio/core/ring.blood` — `f32`, лишняя конвертация int16↔f32.
- **Зависимости и деградация:** Карточка 1. Нет микрофона / занято устройство →
  `no_device`, демон в `IDLE`, TUI показывает ошибку, следующий toggle возможен.
  Откат: удалить `src/mic.blood` и тесты.
- **Как проверить?**
  - `blood test src/mic_tests.blood` → размер куска 3200 B, переполнение очереди
    (drop-oldest + счётчик), recovery после `underrun`, закрытие fd; exit 0.
  - smoke на реальном микрофоне: 10 кусков по 3200 B за ~1 с с непустым сигналом.

---

### Карточка 3. Потоковый клиент Gemini Transcribe Live 1

- **Type:** `exploratory`
- **Зачем?** перенести проверенный конвейер сателлы в реальное время без `google-genai`
  и без утечки ключа.
- **Что?** `src/live.blood`: `LiveTranscriber` поверх sans-I/O `http.WsClient` +
  `http.Socket` + `http.Tls` (схема из Карточки 1). `setup` с
  `model="models/gemini-transcribe-live-1"`, `generationConfig.responseModalities=["TEXT"]`,
  `inputAudioTranscription` (`mode="SMART"`, `languageCodes=[]`),
  `realtimeInputConfig.automaticActivityDetection.disabled=true`, ключ в заголовке
  `x-goog-api-key`. Событие `Ready` только после `BidiGenerateContentSetupComplete`;
  `activityStart` после `Ready`; JSON-кадры `realtimeInput` с base64 PCM каждые
  100 мс; `activityEnd` при остановке. Парсер camelCase-полей:
  `interimInputTranscription` (замещает предпросмотр), `inputTranscription` (в SMART
  замещает документ, `null → ""`), `generationComplete`/`turnComplete`.
  `request_finish(deadline)` **неблокирующий**: выставляет запрос и deadline для
  poll-цикла. Отдача кадра в `send_text` гейтится по `WsClient.tx` (порог 64 КБ,
  иначе drop-oldest); keepalive — кадр тишины 3200 B нулей каждые 60 с при паузе
  PCM (WS Ping/Pong не сбрасывают серверный inactivity-таймер 120 с). Единый
  `map_error()` редактирует URL и значение ключа из всех ошибок SDK/Blood.
  Сборка кадра (base64 → JSON → WS-фрейм) использует один переиспользуемый
  scratch-буфер на сессию (`std.bytes.Bytes.clear()` между кадрами).
- **Как?** Модуль + `src/live_tests.blood` на sans-I/O `WsClient` с записанными
  серверными кадрами (успех, interim→final, пустой ответ, разрыв, SMART-перезапись,
  таймаут финализации, пре-ролл до `Ready`, keepalive, `key` не появляется в строках
  ошибок).
- **Альтернативы:** `WsConn.connect` — линейный сокет, не подходит для одного
  poll-цикла; Python-обёртка сателлы — лишний рантайм, отклонено.
- **Зависимости и деградация:** Карточка 1. WS/модель недоступна → typed-ошибка,
  TUI показывает «не удалось распознать», ключ не логируется; демон не падает.
  Откат: удалить `src/live.blood` и тесты.
- **Как проверить?**
  - `blood test src/live_tests.blood` → все сценарии парсинга/переходов; отдельные
    тесты: при подстановке фиктивного ключа его нет ни в одной строке ошибок;
    гейт `WsClient.tx` (drop-oldest + `dropped++`); переиспользование одного
    scratch-буфера на серии кадров; exit 0.
  - живой smoke: 5-секундная фраза → interim виден до остановки, финал не пустой,
    в логах нет ключа и `key=`.

---

### Карточка 4. Демон, хоткей, TUI-процесс и доставка

- **Type:** `exploratory`
- **Зачем?** собрать сценарий «нажал хоткей → наговорил → текст в исходном окне».
- **Что?** `src/main.blood` (`daemon` / `--toggle` / `--tui`), `src/daemon.blood`
  (таблица переходов из `## Architecture`, один poll-цикл: ALSA fd + WS + Unix-сокет +
  таймеры; `unlink` stale-сокета перед bind, права 0600, SIGTERM/SIGINT cleanup,
  инъектируемый лимит автостопа), `src/ui.blood` (отдельный процесс `pkg/tui`,
  per-session IPC, санитизация управляющих символов из транскрипта),
  `src/focus.blood` (Hyprland IPC: `capture_target`, `restore`),
  `src/deliver.blood` (`wl-copy` через stdin, spawn без захвата stdout/stderr с
  таймаутом, подтверждение владения буфером до `wtype -M ctrl v`),
  `deploy/blood-dictation.service` (`EnvironmentFile=`,
  `After=graphical-session.target`, `Restart=on-failure`, импорт
  `WAYLAND_DISPLAY`, `HYPRLAND_INSTANCE_SIGNATURE`, `XDG_RUNTIME_DIR`),
  `deploy/blood-dictation.env.example`,
  `deploy/hyprland-bind.conf` (хоткей + windowrule `no_focus` для
  `app-id:blood-dictation-tui`).
  Контракт `UiBridge`: `spawn` → `attach` с таймаутом и снапшотом,
  bounded-очередь сообщений до attach, dwell ≥2 с для `Error` перед `Close`,
  `close` с таймаутом и `unlink` per-session сокета; отказ `spawn` (нет `foot`)
  — деградация без TUI, запись и вставка работают; перерисовка не чаще 10 Гц,
  только при изменении текста.
  Контракт `Sink`: `wl-copy --paste-once --sensitive` через stdin, spawn без
  захвата stdio с таймаутом, подтверждение владения буфером, `FocusGuard.restore`
  с ожиданием `activewindow.address == target_addr` (≤300 мс), суммарный таймаут
  доставки ≤2 с; событийно в poll-цикле.
- **Как?** Сначала машина состояний + протокол сокета на fake-ах `MicSource` /
  `LiveTranscriber` / `UiBridge` / `FocusGuard` / `Sink`, потом реальная сборка и
  ручной smoke в Hyprland.
- **Альтернативы:** TUI внутри демона — нет TTY; вставка в текущий фокус без
  `FocusGuard` — текст уходит не туда; `wtype` посимвольно — ломает кириллицу;
  `wl-copy` через `std.sys.Process.run` с захватом вывода — риск зависнуть на
  демонизированном процессе.
- **Зависимости и деградация:** Карточки 1–3. Нет `foot` → деградация без TUI,
  запись и вставка работают. Нет `wl-copy`/`wtype` → hard fail в `Sink`, буфер
  обмена не заполняется, текст остаётся только в TUI до закрытия. Нет `target_window`
  (окно закрылось) или фокус не подтверждён → не вставлять вслепую, ошибка в TUI.
  Откат: `systemctl --user disable --now blood-dictation`, удалить `deploy/`.
- **Как проверить?**
  - `blood check && blood lint && blood test` → exit 0; тесты: таблица переходов,
    протокол сокета (1 байт → 1 байт), второй toggle в `FINALIZING`, автостоп на
    инъектируемом лимите, гейт `WsClient.tx` (drop-oldest + `dropped++`),
    attach/dwell `UiBridge`, ошибка без ключа и пустой финал не вставляются,
    interim/document → `UiBridge`, `tui.TestApp` рендер без escape.
  - `systemctl --user status blood-dictation` → active; `SIGKILL` → рестарт без
    `EADDRINUSE`; в journal есть переходы состояний, `dropped` и timestamps без ключа.
  - Хоткей из браузера/редактора: фокус не ушёл на TUI, русский текст вставился в
    исходное поле; повторный хоткей в `FINALIZING` не создаёт вторую сессию.
  - Нет `GEMINI_API_KEY` → TUI показывает ошибку (dwell ≥2 с), демон жив.
  - Снять baseline нагрузки по протоколу из `## Architecture` (10 с фразы + 60 с
    `IDLE`): `MemoryCurrent`, CPU через `pidstat`, `dropped`, p50/p95 таймстемпов;
    записать в `docs/perf-baseline.md`.

---

### Карточка 5. Документация и ADR

- **Type:** `exploratory`
- **Зачем?** зафиксировать команды запуска, хоткей, источник ключа и решения.
- **Что?** `README.md` (установка Blood, `EnvironmentFile=`, windowrule Hyprland,
  `--toggle`), `ARCHITECTURE.md` (seam, владелец состояния, отдельный TUI-процесс),
  `docs/adr/0001-alsa-and-raw-ws.md` (ALSA FFI + raw `BidiGenerateContent`,
  неаудированный TLS, `Revisit when`), строка в `Projects/INDEX.md` в разделе
  «🔧 CLI, утилиты и десктоп».
- **Как?** По шаблонам проекта; ADR содержит «почему не X» и условия пересмотра.
- **Зависимости и деградация:** Карточка 4; при её отмене документы не пишутся.
- **Как проверить?** `manual review`: команды из `README.md` выполнены, ссылки
  относительные и существуют, ADR содержит альтернативы и `Revisit when`,
  `Projects/INDEX.md` указывает на реальный каталог.
