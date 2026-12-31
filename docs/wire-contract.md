# Wire-контракт: gemini-transcribe-live-1 через raw WebSocket

> Карточка 1 PLAN.md. Дата: 2026-12-26.
> Проект мигрирован на Blood `v0.0.25` (`blood 0.0.25 (store vintage #e480e909)`),
> зависимости запинены в `package.lock` на тег `v0.0.25`
> (commit `427981f4d5a53da52eaa1f70b75170bd23c2de46`); глобальный
> `~/.blood/default` переключён на `v0.0.25`, тулчейн `v0.0.23` удалён.
> Сигнатуры Blood в §6 сняты
> `blood map --sig` по v0.0.23-стору и сверены с исходниками (при миграции
> на v0.0.25 код не менялся, API использованных вызовов совместим —
> `check`/`lint`/`test`/`build` зелёные); все поля протокола — по
> официальному reference.
> Статусы: `ПОДТВЕРЖДЕНО` — проверено лично (код/тест/вывод инструмента).

## 1. Эндпоинт и аутентификация

**Эндпоинт (ПОДТВЕРЖДЕНО).**
`wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent`
— источник: [Live API reference](https://ai.google.dev/api/live)
(метод `BidiGenerateContent`, «WebSocket connection»); тот же путь в
[get-started-websocket](https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket).
Версия API — `v1beta` (совпадает с референсом
`Project-Systems/satella2/satella/agent/gemini_live_transcribe.py:30` — `API_VERSION = "v1beta"`).
Модель `gemini-transcribe-live-1` работает только через `BidiGenerateContent`
(WebSocket) — источник: [Live API overview](https://ai.google.dev/gemini-api/docs/live-api),
таблица «API and transport»; имя ресурса в `setup.model` — формат `models/{model}`
(источник: [api/live](https://ai.google.dev/api/live), `BidiGenerateContentSetup.model`).

**Ключ в заголовке `x-goog-api-key` (ПОДТВЕРЖДЕНО по докам и SDK; сетевая проверка — Карточка 3).**

- Официальный reference Gemini API документирует аутентификацию заголовком:
  «To authenticate, pass your API key in the `x-goog-api-key` header»
  (источник: [Gemini API reference](https://aistudio.google.com/api-reference),
  секция «Base URL and authentication», где WebSocket-база
  `wss://generativelanguage.googleapis.com/ws/...` указана в той же таблице).
- Официальный SDK Google ставит этот заголовок на WebSocket-соединение Live API:
  в `SetRequestHeadersAsync` для API-ключа выполняется
  `clientWebSocket.Options.SetRequestHeader("x-goog-api-key", _apiClient.ApiKey)`
  (источник: [googleapis/dotnet-genai, Live.cs](https://github.com/googleapis/dotnet-genai/blob/main/Google.GenAI/Live.cs));
  тесты `LiveTest.cs` подтверждают ветку ephemeral token
  (`Authorization: Token auth_tokens/…`, `x-goog-api-key` при этом отсутствует).
- Соседний WS-эндпоинт Live Interactions (`/v1beta/interactions/live`) явно
  принимает «`x-goog-api-key` header or `?auth_token=...`»
  (источник: [Live Interactions API](https://aistudio.google.com/docs/live-api/live-interactions)).
- Туториал get-started-websocket использует вариант `?key=YOUR_API_KEY`
  (источник: [get-started-websocket](https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket),
  «Authentication») — он работает, но ключ попадает в URL, а `http.WsError.BadUrl`
  несёт `url: str` (источник: `pkg/http/client/ws_client.blood:88`, v0.0.23) —
  поэтому SPEC выбрал заголовок.
- `http.WsClient.connect` принимает `extra_headers: [(str, str)]` (ПОДТВЕРЖДЕНО:
  сигнатура ниже, раздел 6; `x-goog-api-key` не входит в список зарезервированных
  handshake-заголовков `ws_is_reserved_header` — `pkg/http/client/ws_client.blood:238-251`).
  Офлайн- smoke-тест `WsClient handshake carries x-goog-api-key and reaches Open
  offline` (`src/contract_tests.blood`) подтверждает, что заголовок уходит в
  upgrade-запрос. Живая проверка сервера с моделью `gemini-transcribe-live-1` —
  Карточка 3 (в этой карточке живых запросов к Gemini не было).

## 2. Порядок сообщений

**Клиент → сервер (ПОДТВЕРЖДЕНО).**

1. Первое и единственное сообщение — `BidiGenerateContentSetup`
   («Message to be sent in the first (and only in the first)
   `BidiGenerateContentClientMessage`»; «Clients should wait for a
   `BidiGenerateContentSetupComplete` message before sending any additional
   messages») — источник: [api/live](https://ai.google.dev/api/live),
   `BidiGenerateContentSetup`.
2. Сервер отвечает `setupComplete` — пустое сообщение
   (`BidiGenerateContentSetupComplete`: «Sent in response to a
   `BidiGenerateContentSetup` message»; без полей) — источник: [api/live](https://ai.google.dev/api/live).
   Это событие `Ready` в STATE-машине PLAN.md.
3. После `Ready` — `realtimeInput` с `activityStart`, затем кадры аудио,
   затем `activityEnd`. `activityStart`/`activityEnd` «can only be sent if
   automatic (i.e. server-side) activity detection is disabled»
   — источник: [api/live](https://ai.google.dev/api/live),
   `BidiGenerateContentRealtimeInput.activityStart/activityEnd`; в нашей
   конфигурации `realtimeInputConfig.automaticActivityDetection.disabled=true`
   (`AutomaticActivityDetection.disabled`: «If disabled, the client must send
   activity signals» — тот же источник), что повторяет референс
   `gemini_live_transcribe.py:194-196`
   (`RealtimeInputConfig(automatic_activity_detection=AutomaticActivityDetection(disabled=True))`).

**Сервер → клиент:** `setupComplete` → в записи: `serverContent`
(`interimInputTranscription`, `inputTranscription`, `generationComplete`,
`turnComplete`), после `activityEnd` — финализация (`turnComplete`/
`generationComplete`), либо `goAway` перед разрывом
(`GoAway.timeLeft`: «remaining time before the connection will be terminated
as ABORTED») — источники: [api/live](https://ai.google.dev/api/live),
`BidiGenerateContentServerMessage`, `GoAway`.
Референс сателлы заканчивает сессию на `generation_complete or turn_complete`
(`gemini_live_transcribe.py:235-237`) с таймаутом финализации 45 с
(`:41`, `:287`).

## 3. Поля raw-WS JSON (camelCase)

**Клиентские сообщения (ПОДТВЕРЖДЕНО, источник: [api/live](https://ai.google.dev/api/live)
и [get-started-websocket](https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket)):**

| Поле | Форма | Подтверждение |
|---|---|---|
| `setup.model` | `str`, обязателен, `models/{model}` | api/live, `BidiGenerateContentSetup.model` («required string», формат `models/{model}`) |
| `setup.generationConfig.responseModalities` | `["TEXT"]` | get-started-websocket и live-transcribe примеры: `{"generationConfig": {"responseModalities": ["TEXT"]}}`; для live-транскрипции — TEXT ([live-transcribe](https://ai.google.dev/gemini-api/docs/live-api/live-transcribe), таблица «Response modality») |
| `setup.inputAudioTranscription` | объект `AudioTranscriptionConfig` | api/live, `BidiGenerateContentSetup.inputAudioTranscription` («If set, enables transcription of voice input») |
| `setup.inputAudioTranscription.mode` | `"SMART"` \| `"VERBATIM"` | api/live, `AudioTranscriptionConfig.mode`; по умолчанию `VERBATIM`; `SMART` — disfluency removal + formatting |
| `setup.inputAudioTranscription.languageCodes` | `string[]`, пусто = автодетект | api/live, `AudioTranscriptionConfig.languageCodes`; live-transcribe: `language_codes: []` — automatic detection |
| `setup.realtimeInputConfig.automaticActivityDetection.disabled` | `bool` | api/live, `RealtimeInputConfig` + `AutomaticActivityDetection.disabled` |
| `realtimeInput.audio` | `Blob { data: base64-str, mimeType: str }` | api/live, `BidiGenerateContentRealtimeInput.audio`; форма в примере get-started-websocket («Send audio»): `{"realtimeInput": {"audio": {"data": <base64>, "mimeType": "audio/pcm;rate=16000"}}}`; raw 16-bit PCM 16 kHz LE — тот же пример и [live-api technical specifications](https://ai.google.dev/gemini-api/docs/live-api) («Audio (raw 16-bit PCM, 16 kHz, little-endian)») |
| `realtimeInput.activityStart` | пустой объект `ActivityStart` | api/live, `BidiGenerateContentRealtimeInput.activityStart` |
| `realtimeInput.activityEnd` | пустой объект `ActivityEnd` | api/live, `BidiGenerateContentRealtimeInput.activityEnd` |

Поля `mediaChunks` (deprecated), `audioStreamEnd`, `video`, `text` в `realtimeInput`
существуют, но в нашей конфигурации не используются
(источник: api/live, `BidiGenerateContentRealtimeInput`; `audioStreamEnd` —
«only be sent when automatic activity detection is enabled», у нас disabled).

**Серверные сообщения (ПОДТВЕРЖДЕНО, источник: [api/live](https://ai.google.dev/api/live)):**

| Поле | Форма | Подтверждение |
|---|---|---|
| `setupComplete` | пустой объект | `BidiGenerateContentServerMessage.setupComplete` + `BidiGenerateContentSetupComplete` (без полей) |
| `serverContent.interimInputTranscription` | `BidiGenerateContentTranscription` | api/live: «Low latency transcription updated while the user is speaking. This field is subject to frequent updates» |
| `serverContent.inputTranscription` | `BidiGenerateContentTranscription` | api/live: «Input audio transcription. The transcription is sent independently of the other server messages and there is no guaranteed ordering» |
| `BidiGenerateContentTranscription.text` | `string` | api/live, `BidiGenerateContentTranscription`; в SMART при voice-edit «`text` is unset (treat as `""`)» — [live-transcribe](https://ai.google.dev/gemini-api/docs/live-api/live-transcribe), «Server response fields» |
| `serverContent.generationComplete` | `bool` | api/live: «If true, indicates that the model is done generating» |
| `serverContent.turnComplete` | `bool` | api/live: «If true, indicates that the model has completed its turn» |
| `serverContent.interrupted` | `bool` | api/live (прерывание генерации) |
| `serverContent.waitingForInput` | `bool` | api/live (модель ждёт ввода) |
| `goAway` | `{ timeLeft: string }` | api/live, `GoAway` |
| Прочие поля server message | `toolCall`, `toolCallCancellation`, `sessionResumptionUpdate`, `usageMetadata`, `voiceActivity` | api/live, `BidiGenerateContentServerMessage` — в нашей задаче не используются |

**Транспорт серверных сообщений: binary-кадры, не text (ПОДТВЕРЖДЕНО).**
Живой smoke 2026-12-26 (raw-дамп первого серверного кадра после 101):
`130 26 123 10 32 32 34 115 101 116 117 112 67 111 109 112 108 101 116 101 34 58 32 123 125 10 125 10`
= FIN=1, opcode **0x2 (binary)**, payload 26 B — pretty-print JSON
`{\n  "setupComplete": {}\n}\n`. Вывод: Google Live доставляет JSON-сообщения
сервера **бинарными WS-кадрами**, поэтому `LiveTranscriber.feed` разбирает
`WsMessage.Binary` тем же парсером, что и `Text`
(источник: живой smoke 2026-12-26; до фикса бинарные
кадры игнорировались → `setupComplete` не обрабатывался, сессия висела в
CONNECTING ~8 с и обрывалась).

**Семантика SMART/VERBATIM (ПОДТВЕРЖДЕНО).**
`input_transcription` в `VERBATIM` — авторитетный транскрипт текущего сегмента
(клиент конкатенирует); в `SMART` — кумулятивный очищенный транскрипт всей сессии
(клиент **замещает** буфер); `interim_input_transcription` в `SMART` идёт дословно
и буфер документа не перезаписывает — источник:
[live-transcribe](https://ai.google.dev/gemini-api/docs/live-api/live-transcribe),
секции «Interim and finalized transcriptions» и «Server response fields».
Референс: `gemini_live_transcribe.py:225-234` (`mode == "SMART"` → замещение,
иначе конкатенация; `text or ""`).

## 4. Inactivity-таймаут и лимиты сессии

**Inactivity 120 с (ПОДТВЕРЖДЕНО).**
«If no post-setup client messages (or active model turn output after client
input) occur for 120 seconds, the server closes the WebSocket with code `1008`
(`409 ABORTED`) and **no** `GoAway` message. Protocol-level WebSocket Ping/Pong
frames do not reset this timer.»
Источники: [api/live](https://ai.google.dev/api/live), секция
«WebSocket close codes and inactivity timeout» (таблица кодов + Note);
[get-started-websocket](https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket),
Warning-блок «120-second client inactivity timeout».
Следствие для проекта (решение SPEC §6, не факт Google): keepalive — кадр тишины
3200 B нулей каждые 60 с при паузе PCM; WS Ping/Pong `WsClient`
(`auto_pong: true` по умолчанию, `pkg/http/client/ws_client.blood:141-143`)
серверный таймер не сбрасывает.

**Лимит сессии (ПОДТВЕРЖДЕНО).**
«Live transcription sessions support continuous streaming for up to 10 minutes»
— источник: [live-transcribe](https://ai.google.dev/gemini-api/docs/live-api/live-transcribe),
«Limitations». Проектный потолок 9 минут / 17 280 000 байт PCM (5400 кадров по
3200 B) — расчёт `gemini_live_transcribe.py:36-37` и SPEC §6.

**Возобновление сессии:** `sessionResumption`/`sessionResumptionUpdate` существуют
(api/live), но в v1 не используются (SPEC §5: ротация >9 мин — non-goal).

## 5. Close-коды Live API

Таблица соответствия (ПОДТВЕРЖДЕНО, источник: [api/live](https://ai.google.dev/api/live),
«WebSocket close codes and inactivity timeout»):

| Код | Значение | Типичные причины |
|---|---|---|
| `1000` | Normal Closure | нормальное закрытие клиента или чистый финал сервера |
| `1006` | Abnormal Closure | обрыв транспорта без close-кадра |
| `1007` | Invalid Frame Payload Data | невалидный JSON/setup-параметр |
| `1008` | Policy Violation | **inactivity 120 с** (`409 ABORTED`, без `GoAway`), ключ/квота, дубль resumption-handle |
| `1011` | Internal Error | лимит длительности сессии, `429/5xx` |

Маппер ошибок проекта (SPEC §4) обязан исключать `1008`-причины из «пустого
финаля» и не логировать URL с ключом (см. раздел 1 про `BadUrl`).

## 6. Сигнатуры Blood (сняты по v0.0.23)

Источник сигнатур: `blood map --sig` по v0.0.23-стору (выполнено в корне
проекта, вывод сохранён и сверен с исходниками dev-ветви
`anomalyco/blood@ce7b7a9`; сигнатуры `WsClient.connect`/`receive`/`send_text_into`
в выводе `blood map` и в исходнике совпадают). Все строки кода —
относительно корня репозитория.

### 6.1 `http.WsClient` — pure sans-I/O (ПОДТВЕРЖДЕНО)

```text
pub fn WsClient.connect(host: str, target: str, nonce: [u8; 16],
    extra_headers: [(str, str)], protocol: Option<str>, config: WsClientConfig,
) -> WsClient fails { WsError }
pub fn WsClient.connect_into(host: str, target: str, nonce: [u8; 16],
    extra_headers: [(str, str)], protocol: Option<str>, config: WsClientConfig,
    mut scratch: std.bytes.Bytes,
) -> WsClient fails { WsError }
pub fn WsClient.receive(mut c: WsClient, data: [u8], mut events: Vec<WsEvent>) fails { WsError }
pub fn WsClient.send_text_into(c: WsClient, text: str, mask: [u8; 4],
    mut scratch: std.bytes.Bytes) fails { WsError }
pub fn WsClient.send_text(mut c: WsClient, text: str, mask: [u8; 4]) fails { WsError }
pub fn WsClient.send_binary(mut c: WsClient, data: [u8], mask: [u8; 4]) fails { WsError }
pub fn WsClient.send_ping(mut c: WsClient, data: [u8], mask: [u8; 4]) fails { WsError }
pub fn WsClient.send_pong(mut c: WsClient, data: [u8], mask: [u8; 4]) fails { WsError }
pub fn WsClient.has_tx(c: WsClient) -> bool
pub fn WsClient.tx_view(c: WsClient) -> [u8]
pub fn WsClient.consume_tx(mut c: WsClient, n: u64)
pub fn WsClient.push_unsent_tx(mut c: WsClient, tail: [u8])
pub fn WsClient.has_pending_reply(c: WsClient) -> bool
pub fn WsClient.encode_next_reply(mut c: WsClient, mask: [u8; 4]) -> bool
pub fn WsClient.on_eof(mut c: WsClient, mut events: Vec<WsEvent>)
pub fn WsClient.close(mut c: WsClient, close: WsClose, mask: [u8; 4]) fails { WsError }
pub fn WsClient.close_into(mut c: WsClient, close: WsClose, mask: [u8; 4],
    mut scratch: std.bytes.Bytes) fails { WsError }
pub fn WsClient.phase(c: WsClient) -> WsPhase
pub fn WsClient.closed() -> WsClient
pub fn http.websocket_accept_key(client_key: str) -> str
```

Источники: `pkg/http/client/ws_client.blood` (connect:688, connect_into:592,
receive:1136, send_text_into:1182, tx_view:721, consume_tx:727, has_tx:716,
has_pending_reply:750, encode_next_reply:757, on_eof:1264, close:1244,
phase:703), `pkg/http/websocket.blood:44`; `blood map --sig 'http.WsClient.*'`.

Типы (источник: `pkg/http/client/ws_client.blood`):

- `WsClientConfig { max_frame_bytes: u64 = 1_048_576, max_message_bytes: u64 = 4_194_304, max_header_bytes: u64 = 16_384, auto_pong: bool = true }` (:133-144).
- `WsError` (:87-102): `BadUrl { url }`, `BadHeader { why }` (без URL — подтверждает решение SPEC про заголовок), `BadUpgrade { status, why }`, `BadAcceptKey`, `HeaderTooLarge`, `MaskedServerFrame`, `FragmentedControl`, `ControlTooLarge`, `UnexpectedContinuation`, `InterleavedDataFrame`, `InvalidUtf8`, `TooLarge`, `MalformedFrame`, `InvalidState`.
- `WsEvent` (:123-129): `Opened { protocol: Option<str> }`, `Message(WsMessage)`, `Ping(Vec<u8>)`, `Pong(Vec<u8>)`, `Closed(WsClosed)`.
- `WsPhase` (:106-111): `Handshaking | Open | Closing | Closed`.
- `WsClose` (:47-50): `NoStatus | Status { code: u16, reason: str }`; `WsClosed` (:80-83): `Clean(WsClose) | Abnormal`.
- `WsMessage` (:116-119): `Text(str) | Binary(Vec<u8>)`.

Поведение `connect` (источник: `ws_client.blood:585-699`): валидирует host/target/protocol/каждый extra header до записи байтов; `nonce` — «must come from a cryptographic RNG on live connections (RFC 6455 §4.1)»; пишет GET-upgrade в `tx`/`scratch`; reserved-заголовки (`Host`, `Upgrade`, `Connection`, `Content-Length`, `Transfer-Encoding`, `Sec-WebSocket-*`) отверваются `BadHeader` (:624-626, :238-251).
`nonce` для демона: `std.sys.Random.bytes(n) -> Vec<u8> fails { std.os.Errno }`
(`std/rand.blood:6-9`, `Random.Live` = getentropy; `blood show std.sys.Random`).

### 6.2 `http.Socket` — линейный сокет со своим Poller (ПОДТВЕРЖДЕНО)

```text
pub struct Socket { ... }                                  // h1/socket.blood:522
pub fn Socket.from_fd(move fd: std.os.Fd) -> Socket
    needs { std.sys.Net, std.sys.Poll } fails { std.sys.IoError }        // :536
pub fn Socket.from_tls(move stream: tls.io.Stream) -> Socket
    needs { std.sys.Net, std.sys.Poll } fails { std.sys.IoError }        // :544
pub fn Socket.handshake(move hs: tls.io.Handshake, deadline: u64) -> Socket
    needs { std.sys.Net, std.sys.Poll, std.sys.Clock }
    fails { std.sys.IoError, tls.Error }                                  // :558
pub fn Socket.read(mut s: Socket, mut dst: std.bytes.Bytes, max_bytes: u64,
    deadline: u64) -> u64 needs { std.sys.Net, std.sys.Poll, std.sys.Clock }
    fails { std.sys.IoError, tls.Error }                                  // :661
pub fn Socket.write_all(mut s: Socket, data: [u8], deadline: u64)
    needs { std.sys.Net, std.sys.Poll, std.sys.Clock }
    fails { std.sys.IoError, tls.Error }                                  // :764
pub fn Socket.close(move s: Socket) needs { std.sys.Net, std.sys.Poll, std.sys.Clock }  // :789
pub fn Socket.close_before(move s: Socket, until: u64) ...                // :795
```

Ключевой факт для poll-цикла: `from_fd`/`from_tls` «registers it on a **fresh**
`std.sys.Poller`» (комментарии :534-535, :542-543) — каждый `http.Socket` несёт
собственную очередь, поэтому один общий poll-цикл демона строится на
sans-I/O `WsClient` + `tls.io` напрямую, без `http.Socket`/`WsConn`.
Deadlines — абсолютные монотонные ns от `std.sys.Clock.now()`.
`blood map --sig 'http.Socket.*'` — те же сигнатуры.

### 6.3 `http.Tls` — сервис TLS-транспорта (ПОДТВЕРЖДЕНО)

```text
pub service http.Tls {                                       // tls_service.blood:95
    fn connect(fd_raw_or_token: u64, config: TlsConnectConfig) -> TlsOpened from {} fails { ClientError }
    fn connect_start(fd_raw_or_token: u64, config: TlsConnectConfig) -> TlsStream from {} fails { ClientError }
    fn handshake_within(s: TlsStream, timeout_ns: Option<u64>) -> Option<TlsAlpn> fails { ClientError }
    fn read_within(s: TlsStream, max_bytes: u64, timeout_ns: Option<u64>) -> Option<Vec<u8>> from {} fails { ClientError }
    fn write_some_within(s: TlsStream, data: [u8], timeout_ns: Option<u64>) -> Option<u64> fails { ClientError }
    fn peer_info(s: TlsStream) -> TlsPeerInfo fails { ClientError }
    fn close(move s: TlsStream);
}
pub struct TlsConnectConfig {                                // tls_service.blood:59-64
    pub server_name: str
    pub alpn_h2: bool
    pub timeout_ms: u64 = 0                                  // 0 = default provider
}
pub fn http.Tls.read(s: TlsStream, max_bytes: u64) -> Vec<u8> needs { http.Tls } fails { ClientError }   // :137
pub fn http.Tls.write_some(s: TlsStream, data: [u8]) -> u64 needs { http.Tls } fails { ClientError }      // :150
```

`http.TlsNone` — omit native TLS (`pkg/http/README.md:206`).
Предупреждение pre-alpha: «The Blood TLS and cryptography used by `pkg/http` are
early pre-alpha and unaudited. Do not use them in production. Their APIs will
change. WebSocket handshakes use `std.crypto` even without TLS»
(`pkg/http/README.md:3-6`; дубль в шапке `pkg/http/package.blood`).
`blood map --sig 'http.Tls.*'` — те же сигнатуры.

### 6.4 `pkg/tls/io` — неблокирующий TLS поверх fd (ПОДТВЕРЖДЕНО)

```text
pub struct Handshake { ... }                                 // io/stream.blood:20
pub struct Stream { ... }                                    // io/stream.blood:26
pub fn Handshake.client(move cfg: tls.ClientConfig, move fd: std.os.Fd,
    seed: [u8; 32], now: std.time.Timestamp, now_ms: u64, timeout_ms: u64) -> Handshake   // :92
pub fn Handshake.borrow_fd(h: Handshake) -> std.os.BorrowedFd                            // :105
pub fn Handshake.drive(move state: Handshake, now_ms: u64) -> Drive
    needs { std.sys.Net } fails { HandshakeError }                                        // :167
pub fn Handshake.close(move hs: Handshake) needs { std.sys.Net }                         // :158
pub fn Stream.borrow_fd(s: Stream) -> std.os.BorrowedFd                                   // :106
pub fn Stream.read(move s: Stream, mut plain: std.bytes.Bytes) -> (Stream, Flow)
    needs { std.sys.Net }                                                                 // :276
pub fn Stream.write(move s: Stream, plain: [u8]) -> (Stream, Flow)
    needs { std.sys.Net }                                                                 // :350
pub fn Stream.flush(mut s: Stream) -> Flush needs { std.sys.Net }                        // :385
pub fn Stream.shutdown_write(move s: Stream) -> Shutdown needs { std.sys.Net }           // :481
pub fn Stream.into_fd(move s: Stream) -> std.os.Fd                                        // :493
pub fn Stream.close(move s: Stream) needs { std.sys.Net }                                // :502
pub fn Stream.wants_write(s: Stream) -> bool                                              // :136
pub fn Stream.pending_write(s: Stream) -> u64                                             // :139
pub fn Stream.needs_recv(s: Stream) -> bool                                               // :149
pub enum Flow { Moved { n: u64 }, Blocked, Ended, Failed { error: tls.Error } }           // io/wire.blood:9
pub enum Flush { Done, Pending, Failed { error: tls.Error } }                            // io/wire.blood:12
```

Шапка файла: «EARLY PRE-ALPHA and UNAUDITED. Do not use in production»
(`pkg/tls/io/stream.blood:1-3`). `tls.ClientConfig { server_name, roots: TrustStore,
alpn: Vec<str>, sig_schemes }` (`pkg/tls/types.blood:945-955`).
`blood map --sig 'tls.io.Stream.*'`, `blood map --sig 'tls.io.Handshake.*'` — те же сигнатуры.

### 6.5 `std.sys.Poller` / `std.sys.Poll` — одна очередь на много fd (ПОДТВЕРЖДЕНО)

```text
pub shareable service std.sys.Poll default std.sys.Poll.Live {   // sys/poll.blood:508
    fn open() -> std.sys.Poller fails { std.sys.IoError }
    fn register(mut p: std.sys.Poller, fd: i32, token: std.sys.Token,
        interest: std.sys.Interest) fails { std.sys.IoError }
    fn modify(mut p: std.sys.Poller, fd: i32, token: std.sys.Token,
        interest: std.sys.Interest) fails { std.sys.IoError }
    fn deregister(mut p: std.sys.Poller, fd: i32) fails { std.sys.IoError }
    fn wait(mut p: std.sys.Poller, mut out: Vec<std.sys.PollEvent>,
        timeout_ns: Option<u64>) -> u64 fails { std.sys.IoError }
    fn close(mut p: std.sys.Poller) fails { std.sys.IoError }
    fn batch_capacity() -> u64
}
pub fn std.sys.Poll.register_fd(mut p: std.sys.Poller, fd: std.os.BorrowedFd,
    token: std.sys.Token, interest: std.sys.Interest)
    needs { std.sys.Poll } fails { std.sys.IoError }              // :548
pub fn std.sys.Poll.modify_fd(...)                                // :555
pub fn std.sys.Poll.deregister_fd(...)                            // :562
pub fn std.sys.Poll.wait_timers(mut p: std.sys.Poller,
    mut timers: std.sys.TimerHeap, mut out: Vec<std.sys.PollEvent>,
    timeout_ns: Option<u64>) -> u64
    needs { std.sys.Poll, std.sys.Clock } fails { std.sys.IoError } // sys/timer_heap.blood
```

Факты: Linux — `epoll_create1`/`epoll_ctl`/`epoll_pwait2` (sys/poll.blood:1-13);
регистрация принимает любой `i32` fd и `BorrowedFd` (`register_fd`), событие
несёт токен вызывающего (:511-514, :166-172); `Interest.of(.Readable).with(.Writable)`
(:76-83); `timeout_ns: Option<u64>` — ns, `None` — без таймаута (:524-528);
таймеры — `std.sys.TimerHeap` в том же `wait_timers`.
`blood map --sig 'std.sys.Poll.*'` — те же сигнатуры.

### 6.6 `std.sys.Unix` — Unix-сокеты (ПОДТВЕРЖДЕНО)

```text
pub service std.sys.Unix default std.sys.Unix.Live {           // sys/unix.blood:18
    fn listen(path: str, backlog: i32) -> std.os.Fd from {} fails { std.sys.IoError }
    fn listen_with_mode(path: str, backlog: i32, mode: u32) -> std.os.Fd from {} fails { std.sys.IoError }
    fn connect(path: str) -> std.os.Fd from {} fails { std.sys.IoError }
    fn accept(listener: std.os.Fd) -> std.os.Fd from {} fails { std.sys.IoError }
    fn pair() -> (std.os.Fd, std.os.Fd) from {} fails { std.sys.IoError }
    fn pair_nonblocking() -> (std.os.Fd, std.os.Fd) from {} fails { std.sys.IoError }
    fn peer(fd: std.os.Fd) -> std.os.UnixPeer fails { std.sys.IoError }
}
```

Факты: «Never unlinks: an existing entry fails `EADDRINUSE`, and the caller
removes `path` once the listener is closed» (:19-21) — подтверждает план
stale-unlink перед bind (SPEC §7); `listen_with_mode` publishes exact POSIX
permissions «`mode & 0o777`, independent of the process `umask`» (:22-26) —
для сокета 0600; ошибки: `NotFound`/`Denied`/`ECONNREFUSED` (:27-29);
`pair_nonblocking` — `O_NONBLOCK` с обеих сторон (:34-36).
`blood map --sig 'std.sys.Unix.*'` — слой `std.sys.Unix.Live` (методы сервиса
в `blood map` не перечисляются; сигнатуры взяты из исходника выше).

### 6.7 `std.sys.Net` — TCP (ПОДТВЕРЖДЕНО)

```text
pub shareable service std.sys.Net default std.sys.Net.Live {  // sys/net.blood:53
    fn listen(addr: std.sys.SocketAddr, options: std.sys.ListenOptions) -> std.os.Fd from {} fails { std.sys.IoError }
    fn accept(listener: std.os.Fd) -> std.os.Fd from {} fails { std.sys.IoError }
    fn accept_nonblocking(listener: std.os.Fd) -> std.os.Fd from {} fails { std.sys.IoError }
    fn connect(addr: std.sys.SocketAddr, timeout: Option<std.os.Timespec>) -> std.os.Fd from {} fails { std.sys.IoError }
    fn connect_start(addr: std.sys.SocketAddr) -> std.os.TcpConnectStart from {} fails { std.sys.IoError }
    fn connect_finish(fd: std.os.Fd) fails { std.sys.IoError }
    fn set_nonblocking(fd: std.os.Fd, on: bool) fails { std.sys.IoError }
    fn send(fd: std.os.Fd, bytes: [u8]) fails { std.sys.IoError }
    fn send_from(fd: std.os.Fd, tx: std.bytes.Bytes, from: u64) -> u64 fails { std.sys.IoError }
    fn recv_upto(fd: std.os.Fd, mut into: std.bytes.Bytes, max_bytes: u64) -> u64 fails { std.sys.IoError }  // :120
    fn readable(fd: std.os.Fd) -> u64 fails { std.sys.IoError }                                                 // :122
    fn shutdown_write(fd: std.os.Fd) fails { std.sys.IoError }                                                 // :124
    fn close(move fd: std.os.Fd) fails { std.sys.IoError }
}
```

Свободная функция `std.sys.Net.recv(fd: std.os.Fd, mut into: std.bytes.Bytes) -> u64
needs { std.sys.Net } fails { std.sys.IoError }` (:181) — обёртка над `recv_upto`
с потолком `std.sys.READ_SPARE`; `blood map` показывает именно её.
`connect` возвращает blocking-сокет с `TCP_NODELAY` (:74-77); `connect_start` —
неблокирующий dial (`InProgress` → `connect_finish` после writable, :79-86);
`set_nonblocking` переключает `O_NONBLOCK` (:87-89). Это путь демона к
`wss://`: `connect_start` → poll на writable → `connect_finish` → `set_nonblocking(true)`
→ `tls.io.Handshake.client` на том же fd.
`blood map --sig 'std.sys.Net.*'` — `recv`, `close_quiet`, `sendfile`, слой `Net.Live`.

### 6.8 `std.sys.spawn_io` — дочерний процесс с пайпами (ПОДТВЕРЖДЕНО)

```text
pub fn std.sys.spawn_io(cmd: std.sys.Command, options: std.sys.SpawnOptions)
    -> std.sys.IoChild needs { std.sys.Process } fails { std.sys.IoError }
                                                  // sys/process/capture.blood:412
pub fn std.sys.SpawnOptions.piped() -> std.sys.SpawnOptions   // :386-396
    // stdin: Pipe, stdout/stderr: Stream.Capture, own_group: true, reset_sigpipe: true
```

`IoChild` — структурно линейный (docs :359-367, struct :368): потребляется через
`close`/`close_exit`/`wait`/`abort`/`abort_if_cancelled`/`detach`; все parent-пайпы
`FD_CLOEXEC` + non-blocking (:402-403); при `StdinMode.Pipe` — scoped
`SigpipeGuard`, обрыв пишет `IoKind.BrokenPipe` вместо `SIGPIPE` (:406-408);
`options.detached = true` + `detach` — ребёнок переживает лаунчера (:399-400).
`blood map --sig 'std.sys.spawn_io'` — та же сигнатура.
Применение (Карточка 4): `wl-copy` через stdin без захвата stdout/stderr.

### 6.9 `extern service` + FFI (ПОДТВЕРЖДЕНО, smoke-тест пройден)

Синтаксис (источник: `docs/guide/ffi.md`, сверен с `blood guide ffi` v0.0.23):

```text
extern service Name { fn op(p: T) -> R = "c_symbol"; }
```

- Манифест: `ffi: Ffi { symbols: [...], linux: Link { libs: [...] } }` — точные
  имена или хвостовой `*`; `Ffi.{common,macos,linux,windows}`, `Link` с
  `c_sources/include_dirs/c_flags/libs/lib_dirs/frameworks/ld_flags`.
- `x: [T]`/`mut x: [T]` → `(ptr, size_t)`; `@ptr x: [T]` → плоский `T *`;
  out-параметр `mut x: Option<Ptr<T>>` → C `T **` (образец:
  `std/sys/net.blood:313` `getifaddrs(mut ifap: Option<std.ffi.Ptr<u8>>)`).
- `std.ffi.CStr` — `const char *`, литерал `c"..."` статический;
  `from_str`/`from_bytes` требуют `std.mem.Arena`. Арена-копия просрочен,
  когда выходит область `provide { Arena }`: создание и FFI-вызов должны
  жить в одной области (образец `std/sys/dns.blood:340`). Ловушка Карточки 2:
  `snd_pcm_open` на просроченном указателе → SIGSEGV; исправлено переносом
  вызова внутрь `provide { std.mem.Arena }` (`src/mic.blood` open_capture).
- `std.ffi.{Ptr, MutPtr}` — `@derive(Copy) { priv addr: u64 }`
  (`std/ffi/ptr.blood:24-30`); `from_raw`/`read`/`write`/арифметика требуют
  `std.Unsafe`; `raw`/`null`/`is_null` — нет.
- `fails { std.os.Errno }`: отрицательный результат fails с errno.
- Вызов: `provide { Name } { Name.op(...) }` (образец:
  `std/sys/net.blood:325`, `std/sys/sys_ops_tests.blood:264,272`).

Наш минимальный сервис (`src/alsa.blood`, компилируется и выполняется):

```text
priv extern service Alsa {
    fn snd_pcm_open(mut pcm: Option<std.ffi.MutPtr<u8>>, name: std.ffi.CStr,
        stream: i32, mode: i32) -> i32 fails { std.os.Errno } = "snd_pcm_open";
    fn snd_pcm_close(pcm: std.ffi.MutPtr<u8>) -> i32 fails { std.os.Errno } = "snd_pcm_close";
}
```

C-подписи (источник: `/usr/include/alsa/pcm.h` на этой машине):
`int snd_pcm_open(snd_pcm_t **pcm, const char *name, snd_pcm_stream_t stream, int mode)`
(pcm.h:528-529); `snd_pcm_stream_t`:
`SND_PCM_STREAM_PLAYBACK = 0`, `SND_PCM_STREAM_CAPTURE = 1` (pcm.h:105-110);
`SND_PCM_FORMAT_S16_LE = 2` (pcm.h:131-137: UNKNOWN=-1, S8=0, U8=1, S16_LE=2);
`SND_PCM_NONBLOCK = 0x1` (pcm.h:405);
`libasound.so.2` — `/usr/lib/libasound.so.2` (ldconfig).
Гипотеза «extern service к libasound.so.2 работает без C-обёртки» —
**ПОДТВЕРЖДЕНО**: тест `snd_pcm_open opens the default capture device`
(`src/alsa_tests.blood`) выполнил `snd_pcm_open("default", CAPTURE, 0) == 0`
и `snd_pcm_close(handle) == 0`, `blood test` exit 0.

### 6.10 Вспомогательные std-сигнатуры (ПОДТВЕРЖДЕНО)

- Base64 PCM-кадров: `std.enc.base64_str(bs: [u8], alphabet: std.enc.Base64) -> str`,
  `std.enc.push_base64(mut s: str, bytes: [u8], len: u64, alphabet)`,
  `std.enc.base64_encode_into(bytes, alphabet, mut out) -> u64`
  (`std/enc/base64.blood:355-447`; алфавиты `Standard/StandardNoPad/Url/UrlNoPad`,
  `std/enc.blood:4-14`). Base64 используется и внутри `WsClient` для nonce/accept
  (`pkg/http/websocket.blood:29-36`).
- JSON-парсинг ответов: `std.json.Cursor.new(src: [u8]) -> Cursor`,
  `.field(key) -> Cursor fails { Bad }`, `.index(i) -> Cursor fails { Bad }`,
  `.as_str() -> str fails { Bad }`, `.as_bool() -> bool fails { Bad }`,
  `.kind() -> Kind fails { Bad }`, `.raw() -> [u8] fails { Bad }`
  (`std/json/cursor.blood:550,907,1057,840,694,570,619`);
  `std.json.decode<T>(text) -> T fails { Bad }`, `std.json.encode<T>(x) -> str`
  (`std/json.blood:1144,1219`).
- SHA-1 (внутреннее дело `WsClient`; для собственного nonce не нужен):
  `std.crypto.sha1(data: [u8]) -> [u8; 20]` (`std/crypto/sha1.blood:549`),
  `Sha1.new/update/finish_into` (`std/crypto/sha1.blood:337-477`).
- Таймеры в том же poll-цикле: `std.sys.Poll.wait_timers` (раздел 6.5).

## 7. Один poll-цикл: WS + TLS + ALSA + Unix-сокет

**Составляющие (ПОДТВЕРЖДЕНО, уровень API + офлайн-тест):**

1. `WsClient` — pure sans-I/O: вызывающий сам скармливает байты
   (`receive`), сам качает исходящее (`has_tx`/`tx_view`/`consume_tx`), сам
   маскирует control-ответы (`has_pending_reply`/`encode_next_reply`), сам зовёт
   `on_eof` на обрыве транспорта (`pkg/http/client/ws_client.blood:192-196`).
   Никакого собственного сокета/потока/таймера — значит, его байты и буферы
   живут в цикле демона.
2. `pkg/tls/io` — неблокирующий: `Stream.read/write` возвращают
   `(Stream, Flow)` с `Flow.Blocked` при not-ready (`pkg/tls/io/wire.blood:9`,
   `io/stream.blood:276,350`); fd отдаётся наружу через `Stream.borrow_fd` /
   `Handshake.borrow_fd` → `std.os.BorrowedFd` (`io/stream.blood:105-106`).
3. `std.sys.Poll` — одна очередь на все fd демона: `register/register_fd`
   принимают любой `i32`/`BorrowedFd` с токеном вызывающего
   (`std/sys/poll.blood:511-514,548-550`); `wait` с `timeout_ns` и `wait_timers`
   для keepalive/финализации в той же очереди (:524-528, timer_heap.blood).
4. ALSA даёт poll-descriptors через `snd_pcm_poll_descriptors` (C API
   libasound; Карточка 2) — fd регистрируется в тот же `Poller`.
5. Unix-сокет toggла — `std.sys.Unix.listen/accept` + `std.sys.Net.set_nonblocking`
   → fd в тот же `Poller`.

Итог: все четыре источника событий (WS-plaintext через TLS-fd, ALSA-fd,
Unix-fd, таймеры) обслуживаются одним `std.sys.Poll` с токенами; `WsClient` и
`tls.io` не создают своих очередей **в этом пути**. Ограничение пути: не
брать `http.Socket`/`http.WsConn` — каждый `Socket` заводит собственный
`Poller` (раздел 6.2), а `WsConn` структурно линеен и потребляется
`close`/`abort` (`pkg/http/client/ws_client.blood:1518-1519,1553`) —
это и есть причина отклонения `WsConn.connect` из PLAN.

**Офлайн-доказательство (ПОДТВЕРЖДЕНО, тест пройден):**
`src/contract_tests.blood` — `WsClient.connect` с `extra_headers` → upgrade-запрос
с `x-goog-api-key` → синтетический `101 Switching Protocols` с корректным
`Sec-WebSocket-Accept` (SHA-1+base64 от nonce, `http.websocket_accept_key`) →
`WsEvent.Opened`, фаза `Open` → `send_text_into(setup_frame, mask, scratch)`
→ маскированный text-кадр в scratch-буфере. Сеть не использовалась.

**Что осталось живым контролем (не ГИПОТЕЗЫ, а границы карточки 1):**
сборка одного цикла с реальными ALSA-fd и TLS-хендшейксом — Карточка 4
(таблица переходов и poll-цикл `daemon`); все составляющие API подтверждены здесь.

## 8. Smoke-итог карточки 1

| Проверка | Команда | Результат |
|---|---|---|
| Версия Blood | `blood --version` | `blood 0.0.23 (#304e45c1, store vintage #ce5d0f30)`, exit 0 |
| Установка | `sh install.sh --version 0.0.23` | exit 0; SHA-256 сверен внутри install.sh из GitHub Release (fail-closed до распаковки) |
| Каркас | `blood check && blood lint && blood test` | `ok: check` / `ok: 0 lint findings` / `executed=3 passed=3 failed=0`, exit 0 |
| Сборка setup-кадра | `blood test src/contract_tests.blood` | passed, exit 0 |
| WsClient offline | тот же прогон | passed (extra_headers → 101 → Open → masked frame), exit 0 |
| extern service ALSA | `blood test src/alsa_tests.blood` | `snd_pcm_open("default", CAPTURE, 0) == 0`, `snd_pcm_close == 0`, exit 0 |

Зависимости: `http`, `tui`, `audio` (плюс 9 транзитивных, `package.lock`:
12 verified dependencies). Системная зависимость, добавленная вне плана карточки:
`clang` 23.1.5 (pacman) — Blood v0.0.23 требует Clang 16+ для нативного
движка тестов (`blood test` refused без него: «could not start clang …
Blood requires Clang 16+»). Причина: без компилятора `blood test` не выполняет
ни один тест.

## 9. Открытые пункты (после карточки 1)

| Пункт | Статус | Где закрывается |
|---|---|---|
| Живое принятие `x-goog-api-key` сервером с моделью `gemini-transcribe-live-1` | документировано (раздел 1) + поведение SDK; сетевой проверки в этой карточке не было (живых запросов к Gemini не выполнялось) | Карточка 3 (живой smoke) |
| `snd_pcm_poll_descriptors`/`snd_pcm_set_params` 16 kHz s16le mono на ALSA `default` (PipeWire/pulse) | C-заголовки есть (ПОДТВЕРЖДЕНО); поведение устройства — открыто | Карточка 2 |
| Сборка poll-цикла с реальными fd и таймерами | составляющие API подтверждены (раздел 7); живая сборка — Карточка 4 | Карточка 4 |
| Поведение `wl-copy`/`wtype`/Hyprland IPC из `systemd --user` | открыто по ревью (отчёт №3, допущения 4-5) | Карточка 4 |

## 9. Карточка 4: демон, хоткей, UI-протокол, доставка, трей

Все факты ниже — `ПОДТВЕРЖДЕНО` живым прогоном на этой машине
(2026-12-27); источник каждого факта указан в скобках.

### 9.1 Запуск и хоткей

- Демон — systemd user service `deploy/blood-dictation.service`
  (`EnvironmentFile=%h/.config/systemd/user/blood-dictation.env`, 0600,
  `PassEnvironment=WAYLAND_DISPLAY HYPRLAND_INSTANCE_SIGNATURE XDG_RUNTIME_DIR`,
  `Restart=on-failure`; `systemctl --user is-active` = active). Ключ
  `GEMINI_API_KEY` читается только из env-файла, в журнал не попадает
  (источник: `deploy/blood-dictation.service`,
  `journalctl --user -u blood-dictation`).
- Хоткей — **CTRL+SPACE** (решение пользователя, отменяет SUPER+SPACE из SPEC;
  SUPER+SPACE возвращён Omarchy menu): `~/.config/hypr/bindings.lua:96`
  `o.rebind("CTRL + SPACE", "Blood dictation", "<binary> --toggle")`;
  `hyprctl binds -j` показывает `SPACE 4 'Blood dictation'` (ctrl=4),
  `SPACE 64 'Omarchy menu'` (super=64). Шаблон — `deploy/hyprland-bind.conf`.
- `std.os.args()` возвращает аргументы **без имени программы**
  (`std/os.blood:487`) → режим в `args[0]`, сокет TUI в `args[1]`
  (`src/main.blood:80-84`). Источник: живой тест `--toggle` (раньше чтение
  `args[1]` роняло toggle-клиент во второй демон).
- Основной сокет `$XDG_RUNTIME_DIR/blood-dictation.sock` (0600, stale unlink
  перед bind): 1 байт `0x01` toggle → 1 байт состояния (`IDLE=0`,
  `CONNECTING=1`, `RECORDING=2`, `FINALIZING=3`). Единственный писатель —
  демон (`src/daemon.blood:184-195`, `src/main.blood:207-235`).
- Транспорт — на сессию (`daemon_session`, `src/main.blood:294`): один toggle
  = один `http.Socket` (TCP+TLS handshake блокирующе, ~300 мс), WS-байты
  читаются неблокирующим probe (`WS_PROBE_WAIT_NS = 30 мс`) в poll-цикле
  session (ALSA fd + unix toggle + сигналы). Источник: `src/main.blood`,
  живой прогон (`event=ready` ~1 с после toggle).
- Демон резидентный: возврат в IDLE после сессии не завершает процесс
  (`signaled` отдельно от `quit`, `src/main.blood:345-349`); SIGKILL-рестарт
  снимает stale-сокет без EADDRINUSE. Источник: живой тест SIGKILL + journal.

### 9.2 ALSA (дополнение к §6.9)

- `snd_pcm_start(h)` после `snd_pcm_open` + `snd_pcm_set_params` обязателен:
  pipewire-alsa capture остаётся в `PREPARED` до первого чтения, poll-фд
  молчит (probe `micpoll`: 0 событий за 5 с до start, 20 событий за 5 с
  после; `readi` блокирующе работает и запускает поток). Без start демон
  висел в дедлоке (`mic_chunks=0`, WS close 1007). Источник: живой probe +
  `src/mic.blood:77-90`, `src/alsa.blood`, `package.blood` (`ffi.symbols`).
- Экспорт `snd_pcm_start` в `/usr/lib/libasound.so.2` подтверждён `nm -D`.

### 9.3 UiBridge / OSD

- OSD-процесс (2026-12-31): `<repo>/deploy/native-osd/blood-overlay <sock>`,
  запускается из `UiBridge.spawn` (путь — `overlay_bin_path(self_path)`),
  сокет `$XDG_RUNTIME_DIR/blood-dictation-tui-<pid демона>` (0600),
  attach-байт `'A'`, attach ленивый (`tick`) ≤ `UI_ATTACH_READ_MS = 500`.
  До 2026-12-31 fallback был `python3 deploy/blood-overlay.py` (GTK4).
  Источник: `src/uibridge.blood:444-511`, `deploy/native-osd/osd.c`,
  `docs/plan-native-osd.md`.
- Протокол демон→OSD: `'S' state:u8 len:u32le text` (снапшот),
  `'I'/'D'/'E' len:u32le text` (interim/document/error),
  `'L' level:u8` (RMS микрофона 0..255, 2 байта; `pcm_level_rms`:
  `isqrt(sum(x^2)/N)*64/256`, насыщение на ~3% шкалы),
  `'C' len:u32le ""` (close). OSD→демон: `'A'`; выход OSD = hangup
  (ранний ack для error-dwell). Источник: `src/uibridge.blood`,
  `src/main.blood`, `src/ui.blood`.
- Вид оверлея (ПОДТВЕРЖДЕНО живыми скриншотами `grim` 2026-12-27 и
  2026-12-31): канон — `deploy/omarchy-plugin/blood-dictation/Service.qml`;
  нативный fallback — C99 `libwayland-client` + `zwlr_layer_shell_v1` v4
  (`set_keyboard_interactivity(NONE)`, слой `overlay`, якорь снизу по центру,
  margin 67 логических px, `set_buffer_scale(scale)`, namespace
  `blood-dictation-overlay`), `wl_shm` (memfd, 2 буфера по `release`) +
  `cairo`/`freetype2` (`ttf-liberation`), карточка 184 / 216 / 392px, база
  40px, хвост текста ≤110 символов, скругления 24/16px; цвета из
  `~/.local/state/omarchy/current/theme/colors.toml` (фон `#1a1b26`,
  текст `#a9b1d6`, акцент `#7aa2f7`, рамка `#292e42`, ошибка `#f7768e`),
  дефолт Tokyo Night.
  Память нативного fallback: бинарник 52 КБ, PSS 2.1–7.1 МБ (живой прогон
  `blood-overlay` без Omarchy: 3.45 МБ) вместо ~47 МБ у прежнего GTK4.
  Источник: `deploy/native-osd/osd.c`, `deploy/native-osd/frames.c`,
  `deploy/native-osd/tests.c`, замер `/proc/<pid>/smaps_rollup`, `grim`.
- Отмена (2026-12-27): клик по ✕ в оверлее (Gtk.GestureClick + hover) шлёт
  `CANCEL_BYTE = 0x02` в основной сокет демона (`$XDG_RUNTIME_DIR/blood-dictation.sock`)
  и получает байт состояния; `daemon_serve_toggle` различает `0x01` (Toggle)
  и `0x02` (Cancel); CLI `--cancel` — тот же байт. `DaemonEvent.Cancel`:
  Idle→Idle, Connecting/Recording/Finalizing→Idle; эффекты — закрыть
  микрофон, очистить target, `UiBridge.close()` без error-dwell и без
  вставки/копирования. ПОДТВЕРЖДЕНО: CLI `--cancel` на RECORDING-сессии
  (журнал `cancel state=IDLE`, `session end state=IDLE`, буфер не тронут —
  `SENTINEL` остался) и реальный клик через виртуальный указатель по
  layer-surface (оверлей закрылся, журнал `cancel state=IDLE`). Источник:
  `src/daemon.blood`, `src/main.blood`, `deploy/native-osd/osd.c`,
  `src/daemon_tests.blood` (58/58).
- Legacy TUI (`src/ui.blood --tui`, `foot --app-id=blood-dictation-tui`):
  парсер кадров (вкл. `'L'`), компактный рендер `ui_live_excerpt`; правило
  `o.window("blood-dictation-tui", { no_focus = true, no_initial_focus = true,
  float = true, size = "520 112", move = "1020 1261" })` в
  `~/.config/hypr/hyprland.lua` оставлено для него и живым OSD не
  используется. Источник: `src/ui.blood`, `~/.config/hypr/hyprland.lua`.

### 9.4 FocusGuard и Sink (доставка)

- `FocusGuard.capture_target()` → `hyprctl activewindow -j` → поле `address`:
  при старте (toggle в IDLE, до spawn TUI) и повторно на стопе (toggle в
  RECORDING). Вставка идёт в окно, где нажат стоп; старт в A, переключение в
  B, стоп в B → вставка в B (живой сценарий 2026-12-27). `restore(addr)` в
  Hyprland 0.56 Lua:
  **требуется `hl.dispatch(hl.dsp.focus({window='address:<addr>'}))`** —
  голый `eval "hl.dsp.focus(...)"` возвращает диспетчер и отвечает `ok`,
  но фокус не переносит (паттерн `/usr/share/omarchy/default/hypr/monitor-workspaces.lua:332`).
  Подтверждение `activewindow.address == addr` в цикле ≤300 мс
  (`src/focus.blood:45-72`).
- **Отклонение от PLAN seam 5**: `wl-copy --sensitive` (plain) вместо
  `wl-copy --paste-once`. Живой тест: `--paste-once` выходит после stdin
  и не обслуживает paste (`wl-paste` пуст); plain `--sensitive` форкается
  и отдаёт буфер. Источник: живой тест 2026-12-26, wl-clipboard 2.3.0
  (`wl-copy --help`: `--sensitive` = «Hint that the content is sensitive»).
- Ключевые исправления доставки (`src/deliver.blood`), все проверены живо:
  1. `std.sys.IoChild.detach()` вместо `abort()`: `abort()` при
     `own_group: true` шлёт `kill(-pgid)` и убивает форкнутый `wl-copy`,
     держащий буфер (`kill -TERM -$p` → `wl-paste` «Nothing is copied»).
  2. `wl-paste -n -t text/plain`: без `-n` добавляется `\n` (19 B → 20 B),
     `clipboard_matches` ложно всегда; плюс retry до 800 мс на асинхронное
     завладение буфером форкнутым процессом.
  3. `wtype -M ctrl v` после подтверждения фокуса; суммарный таймаут
     ≤DELIVER_TIMEOUT_MS (2 с). Лог шагов (`deliver clipboard_owned=…`,
     `deliver focus_restored=…`, `deliver paste_sent`) не несёт текст и ключ.

### 9.5 Трей

- Исторически (python-dbus): отдельный systemd user service запускал
  `deploy/blood-tray.py` (python-dbus + GLib). **Сейчас заменено**: см. §9.9
  (Blood-трей `tray/`, бинарник `blood_tray`). Описание python-хелпера ниже —
  историческое. `org.kde.StatusNotifierItem` у
  Quickshell `org.kde.StatusNotifierWatcher` и `com.canonical.dbusmenu` с
  пунктом «Выйти из приложения» → `systemctl --user stop blood-dictation
  blood-dictation-tray`.
- Сигнатуры watcher'а Quickshell (ПОДТВЕРЖДЕНО `gdbus introspect`):
  `RegisterStatusNotifierItem(in s service)` — **один** аргумент
  «`bus_name/object_path`»; com.canonical.dbusmenu (спека Quickshell/Helix):
  `GetLayout(iias)→u(ia{sv}av)`, `GetGroupProperties(aias)→a(ia{sv})`,
  `GetProperty(is)→v`, `Event(isvu)`, `AboutToShow(i)→b`. python-dbus 1.5
  не экспонирует `dbus.Variant` — значения для `v`/`a{sv}` оборачиваются
  автоматически. Источник: `deploy/blood-tray.py`, `gdbus introspect`,
  `gdbus call ... RegisteredStatusNotifierItems` →
  `org.blood.Dictation/org/blood/Dictation`, тест `Activate` → оба сервиса
  inactive и запись исчезла из watcher'а.

### 9.6 Итог живого E2E и перф

- `docs/perf-baseline.md`: 60 с IDLE (RSS 4300 KiB, ~6.2 мс CPU / 61 с),
  10 с фраза → `deliver clipboard_owned=true`, `focus_restored=true`,
  `paste_sent`, `event=final`, `dropped=0`, `sent=284800 B`, `mic_chunks=89`;
  буфер содержит непустой кириллический транскрипт.
- Защита от ответов-отказов ассистента (живой регресс 2026-12-27,
  `src/live.blood:291-318`): SMART voice-edit иногда кладёт в
  `serverContent.inputTranscription.text` не расшифровку, а ответ модели
  («I'm sorry, I can't help you with that.», «…I don't have any previous text
  to work with…») при отсутствии голоса. `live_is_assistant_refusal`
  отсекает такие строки в `interimInputTranscription` и `inputTranscription`;
  `t.doc` остаётся пустым → `Final("")` → тихий `UiBridge.close()` без
  error-пути и без вставки (с 2026-12-31; ранее показывалась «пустая
  расшифровка»), `DaemonError.EmptyTranscript` сохранён как тип. Регресс-тест в `src/live_tests.blood`; живой
  тест тишины (null sink, 2 с): `deliver` не вызывался, буфер не изменён.
- Ограничения (честно): фактическая вставка в синтетическое окно `foot`
  проверена только по exit-коду `wtype` (текст в приёмнике не появился —
  `ГИПОТЕЗА`: особенность IME/фокуса foot); интермиттентное «блокирование
  пробела» при старте — `ГИПОТЕЗА`, статистически не воспроизведено.

### 9.7 Обновление 2026-12-27 (оптимизация, фильтры, стабильность)

- `UiBridge.spawn` асинхронный (без ожидания attach ≤500 мс); attach ленивый
  через `tick` из poll-цикла; `state()` шлёт Snapshot при смене состояния;
  OSD закрывается сразу на stop/отмене (`UiBridge.close`), не дожидаясь финала.
  Источник: `src/uibridge.blood`, `src/daemon.blood`, `src/main.blood`; тест
  `UiBridge.Foot: tick attaches before first interim...`.
- Poll-цикл: `POLL_SLICE_MS=5`, `WS_PROBE_WAIT_NS=2` (было 25/30); замер
  `docs/perf-baseline.md` §5 (toggle_handle 11–13 мс, est_tls 186–383 мс,
  hotkey→Ready 520–555 мс, stop→paste 33–34 мс — ПОДТВЕРЖДЕНО journal).
- `FocusGuard.restore`: сначала `activewindow`, `eval` только при несовпадении
  фокуса; `clipboard_matches` — пауза 8 мс между попытками. Источник:
  `src/focus.blood`, `src/deliver.blood`.
- Текст всегда копируется в буфер (`Sink.copy` при отсутствии целевого окна);
  `wtype -M ctrl v -m ctrl` — явный release модификатора (залипший Ctrl
  превращал Space в CTRL+SPACE). Источник: `src/deliver.blood`.
- Фильтры: `live_is_assistant_refusal` дополнен ассистентскими заготовками
  («I am ready to help…», «please provide the text…»); `live_is_non_speech`
  отбрасывает строки без букв/цифр (эмодзи `👁`/`👀`, знаки; VS16 не буква).
  Источник: `src/live.blood`, `src/live_tests.blood` (58/58 passed).
- Reap потомков: `waitpid(-1, WNOHANG)`; `wait_no_reap` — WNOWAIT, в цикле
  давал busy-loop (ОПРОВЕРГНУТО). Источник: `src/main.blood`, journal 11:47.
- Трей: retry каждые 2 с + `NameOwnerChanged` (вотчер поднимался позже трея).
  Источник: `deploy/blood-tray.py`; `RegisteredStatusNotifierItems` содержит
  `org.blood.Dictation/org/blood/Dictation`.
- Сервер может закрыть сессию кодом `1011` (internal error Gemini) — наблюдено
  2026-12-27 11:46:50; это не ошибка клиентского транспорта; демон → IDLE.
- OSD (2026-12-31): нативный C99 layer-shell fallback `deploy/native-osd/blood-overlay`
  заменил Python/GTK4; канон вида — `Service.qml` (карточка, точка-пульс,
  реактивная волна по RMS, таймер, ✕, текст курсивом с кареткой; цвета из
  темы Omarchy); legacy `foot`-TUI и `ui_live_excerpt` остались для `--tui`.
  Детали и замеры — §9.3. Источник: `deploy/native-osd/osd.c`,
  `src/uibridge.blood`, `src/main.blood`, `src/ui.blood`, `src/ui_tests.blood`.

### 9.8 Миграция компилятора Blood v0.0.23 → v0.0.25 (2026-12-27)

Все факты — `ПОДТВЕРЖДЕНО` на ветке `upgrade-blood-0.0.25`:

- `blood toolchain install 0.0.25` установил тулчейн в
  `~/.blood/toolchains/v0.0.25/blood`; на момент миграции `~/.blood/default`
  не менялся (`readlink -f` → `~/.blood/toolchains/v0.0.23`), вне проекта
  `blood --version` → `0.0.23`. После приёмки: ветка влита в `master`,
  `blood toolchain default 0.0.25`, тулчейн `0.0.23` удалён.
- Пин проекта: `toolchain: "0.0.25"` в `package.blood` (`blood toolchain use
  0.0.25`); в корне проекта `blood --version` → `0.0.25`.
- `blood pkg update`: обновлены 12 записей `package.lock`, у `http`, `tui`,
  `audio` появился `ref: "refs/tags/v0.0.25"`, commit
  `427981f4d5a53da52eaa1f70b75170bd23c2de46`.
- Миграция: `blood rewrite --to 0.0.24 --from 0.0.23 --apply --allow-dirty` —
  `0 files changed, 43 notes` (заметки о `http.Pool.close/send/clear` —
  ложные срабатывания на одноимённых методах; фактического `http.Pool` в коде
  нет); `blood rewrite --to 0.0.25 --from 0.0.24` — `0 files would change`.
  Ручных правок кода, протокола OSD/демона и поведения не потребовалось.
- Проверки: `blood check` ok; `blood lint` exit 0 (7 принятых advice,
  0 warning — как в базе); `blood test` 58/58 passed; `blood build -o
  blood_dictation` ok.
- Живой прогон через null-sink (WAV 6.8 с, GTK4-приёмник для вставки):
  OSD-оверлей появился (карточка 184px, текст курсивом, 9-столбиковая волна,
  таймер, ✕ — скриншоты `grim`), `stop→paste` вставил текст в окно-приёмник и
  оставил его в `wl-paste`; отдельный прогон с `--cancel` — тихий IDLE, буфер
  не изменён, вставки нет, оверлей закрыт. `perf stage=` (устойчивый прогон):
  `toggle_handle 13 мс`, `est_tls 215 мс`, `hotkey→Ready 543 мс`,
  `stop→paste 34 мс` — в пределах ориентира v0.0.23. Первый прогон дал
  сетевой выброс `est_tls 2103 мс` / `Ready 4032 мс` (повторный прогон —
  543 мс; на код не списывается). Default source восстановлен, null-sink
  выгружен, `blood-overlay.py`/`foot` после сессий не остались.

### 9.9 Резидентный OSD, Blood-трей и тёплый транспорт (2026-12-27)

- **Трей на Blood** (`tray/src/main.blood`, `tray/src/dbus.blood`,
  `tray/package.blood`): свой D-Bus wire-кодек поверх `std.sys.Unix` (SASL
  EXTERNAL, `Hello`, `RequestName`, `AddMatch`, method call/return, Properties,
  Introspectable), SNI `org.blood.Dictation/org/blood/Dictation` + dbusmenu
  `/Menu`; юнит `blood-dictation-tray.service` запускает `blood_tray`. Живой
  замер: RSS 2.4 МиБ / PSS ~0.6 МиБ (было 28.5/15.8), 1 поток, CPU ~0;
  `GetAll`/`GetLayout`/`GetGroupProperties`/`GetProperty` проверены `gdbus`,
  `Category=ApplicationStatus`. Источник: `tray/`, `gdbus call`, `smaps_rollup`.
- **Тёплый TCP/TLS-транспорт** (`src/main.blood`): в IDLE демон держит
  `Option<http.Socket>`, на toggle — `daemon_warm_probe` 0.2 мс, после сессии
  и раз в 45 с пересоздаёт (`WARM_REFRESH_NS`), при отсутствии/смерти —
  fallback `daemon_establish`. Живой null-sink: `perf stage=transport
  warm=true dt_ms=0`, `hotkey→Ready` 313–513 мс (было p50 548 мс, TLS ~226 мс).
  Источник: `src/main.blood`, journal, `docs/perf-baseline.md` §7.
- **Резидентный OSD Omarchy shell** (`deploy/omarchy-plugin/blood-dictation/`,
  id `medellin17.blood-dictation`, Quickshell): `SocketServer` на
  `$XDG_RUNTIME_DIR/blood-dictation-osd.sock`, `PanelWindow` по размеру
  карточки (слой overlay, низ по центру, keyboard none). Демон
  `UiBridge.spawn` сначала подключается к этому сокету и шлёт кадры
  hex-строками построчно (тот же бинарный протокол `S/I/D/E/L/C`), fallback —
  `deploy/native-osd/blood-overlay`. Живой null-sink + `grim`: отдельных процессов
  оверлея нет; `omarchy-shell` +4.1 МиБ PSS на время показа, после скрытия
  ~0; старый Python/GTK4-процесс — пик ~48.7 МиБ на сессию. Источник:
  `src/uibridge.blood`, `deploy/omarchy-plugin/blood-dictation/Service.qml`,
  `docs/perf-baseline.md` §8.
- Документация обновлена под эти изменения; `blood test` 58/58, `tray` 4/4,
  `blood lint` 0 warning в обоих пакетах.

## 10. Источники

- Blood: `anomalyco/blood` dev `ce7b7a9ae12bccac1397bf9c4e6d2bdb6b6eb5d8`
  (sparse-клон `/tmp/opencode/blood-src`), теги `v0.0.23@f3fc22cb` и
  `v0.0.25@427981f4` в `package.lock`; `blood map --sig` v0.0.23-стора;
  `~/.blood/toolchains/v0.0.25/share/skill/SKILL.md`;
  `docs/guide/ffi.md`, `pkg/http/README.md`, `pkg/http/client/ws_client.blood`,
  `pkg/http/websocket.blood`, `pkg/http/h1/socket.blood`, `pkg/http/tls_service.blood`,
  `pkg/tls/io/stream.blood`, `pkg/tls/io/wire.blood`, `pkg/tls/types.blood`,
  `std/sys/poll.blood`, `std/sys/unix.blood`, `std/sys/net.blood`,
  `std/sys/process/capture.blood`, `std/rand.blood`, `std/enc*`, `std/json*`,
  `std/crypto/sha1.blood`, `std/ffi/ptr.blood`.
- Google: [Live API reference](https://ai.google.dev/api/live),
  [get-started-websocket](https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket),
  [live-transcribe](https://ai.google.dev/gemini-api/docs/live-api/live-transcribe),
  [live-api overview](https://ai.google.dev/gemini-api/docs/live-api),
  [api-key](https://ai.google.dev/gemini-api/docs/api-key),
  [Gemini API reference](https://aistudio.google.com/api-reference),
  [googleapis/dotnet-genai Live.cs](https://github.com/googleapis/dotnet-genai/blob/main/Google.GenAI/Live.cs).
- Референс: `Project-Systems/satella2/satella/agent/gemini_live_transcribe.py:29-45,190-325`.
- Система: `/usr/include/alsa/asoundlib.h`, `/usr/include/alsa/pcm.h`,
  `/usr/lib/libasound.so.2` (ldconfig).
- Проект: `SPEC.md`, `PLAN.md` (Карточка 1).
### 9.9 Стабильность CONNECTING (2026-12-29)

- `Toggle` в `CONNECTING` — перезапуск попытки (не отмена); отмена — `Cancel`/
  `--cancel`. Попытка на свежем сокете, `ChunkQueue` сохраняется
  (`LiveTranscriber.restart`). Источник: `src/daemon.blood`, `src/main.blood`,
  `src/live.blood`, тест `handle: toggle in CONNECTING restarts...`.
- Авто-retry×1 в `CONNECTING` для `Closed {1007,1011,1015}`, `Disconnected`,
  `Transport`; `1008`/прочие коды, `MalformedServer`, `ConnectTimeout`,
  микрофон не ретраятся; отказ `LiveTranscriber.restart` — `FailedTerminal`
  без retry. Источник: `daemon_retry_decision`, `daemon_tests`.
- Журнал: `event=restart trigger=toggle`, `event=retry attempt=1 reason=...`,
  `event=error ... reason=...` (reason санитизирован `log_sanitize_reason`,
  ≤200 ASCII, секреты/URL → `[redacted]`); `perf stage=transport
  warm_hit=true|false`, `attempt=N`, `attempt_ms`; `ConnectTimeout` логируется.
  Источник: `src/main.blood`, живой null-sink 29.12 12:50
  (`event=restart`, `transport warm_hit=false attempt=1`, `event=ready`).
- `ConnectTimeout` — `event=error` один раз; ошибки `feed/eof` обрабатываются
  (ранее терялись). Источник: `src/main.blood`.
- **Обрыв WS в `FINALIZING` (1011 до `turnComplete`, 29.12 17:58:11):** сервер
  закрывает сессию после stop и до финального кадра; `live_handle_closed`
  отдаёт `LiveEvent.Error(Closed{1011})`, `t.doc` сохраняется. Демон в
  `FINALIZING + .Failed` вставляет последний `LiveTranscriber.text(d.live)`
  (аналогично `FinalizeTimeout`), при пустом тексте — error-путь без вставки;
  `event=error` в `main.blood` дописывает санитизированный `reason=`. После
  `UiBridge.close()` на stop `UiBridge.error()` переоткрывает резидентный OSD,
  иначе ошибка терялась из-за `dead=true`. Источник: journal 29.12
  12:50:55/17:56:49/17:58:11, `src/daemon.blood`, `src/main.blood`,
  `src/uibridge.blood`, `src/daemon_tests.blood`.
- **Реплей PCM при 1011 (2026-12-29, reason `high demand`):** `daemon_session`
  держит bounded-копию всех PCM-кусков (`REPLAY_MAX_BYTES = 6_400_000`,
  200 с); при `.Closed{1011}` (или `high demand` в reason) в
  `RECORDING`/`FINALIZING` демон посылает `DaemonEvent.Replay` вместо
  `.Failed`: `RECORDING|FINALIZING + Replay → CONNECTING`,
  `daemon_begin_replay` закрывает ALSA/OSD, вызывает `LiveTranscriber.start`
  и сохраняет `target_addr`; новая попытка отдаёт буфер с пайсингом
  `REPLAY_STEP_NS = 40_000_000` (40 мс / 100 мс аудио), затем
  `daemon_handle(.Toggle)` → `activityEnd` → `Final` → `Sink.deliver`.
  Реплей не более одного на сессию (`replayed`), при отказе — обычный
  error-путь/последний `inputTranscription`. Источник: journal 18:16:44 /
  18:36:53 / 18:37:00, `docs/plan-pcm-replay.md`, `src/main.blood`,
  `src/daemon.blood`, `src/main_tests.blood`, `src/daemon_tests.blood`.
   Обновление 2026-12-31: при 1011 на стопе (`FINALIZING`) с уже распознанным
   текстом реплей не запускается — `daemon_replay_needed` пропускает его, а
   `.Failed` доставляет `daemon_fallback_text`; если реплей всё же нужен,
   `daemon_begin_replay` переоткрывает OSD в состоянии `FINALIZING`
   (спиннер «Расшифровка…»), а не оставляет экран пустым. Источник: journal
   31.12 16:37:53–16:41:04, `src/live.blood`, `src/daemon.blood`,
   `src/main.blood`, `src/live_tests.blood`, `src/daemon_tests.blood`,
   `src/main_tests.blood`.
- **Запасной текст из interim (2026-12-31):** `LiveTranscriber.last_interim`
   хранит последний принятый `interimInputTranscription` (после фильтров
   `live_is_assistant_refusal` / `live_is_non_speech`; сбрасывается в `start` и
   `restart`). `daemon_fallback_text` возвращает `doc`, иначе `last_interim`;
   в `FINALIZING` при `.FinalizeTimeout` и `.Failed`/`.FailedTerminal`
   вставляется именно он. Превью больше не выбрасывается при обрыве WS до
   `turnComplete` (1011 high demand на длинной диктовке), поэтому вместо
   минутного PCM-реплея текст вставляется сразу. Источник: journal 31.12
   16:40:09–16:41:04, `src/live.blood:452-484`, `src/daemon.blood`,
   `src/main.blood`, `blood test` 76/76.
