# План оптимизации скорости (2026-12-27)

Запрос пользователя: «разбери проект и подготовь план оптимизации скорости».
Статус документа: план, **код/SPEC/PLAN не изменялись**.

Статусы утверждений: `ПОДТВЕРЖДЕНО` — прочитано в коде/запущено лично;
`ГИПОТЕЗА` — оценка без замера; `ОПРОВЕРГНУТО` — проверено, не подходит.

## 0. Цель и метрики

Целевые отрезки (снимать монотонными метками, ns → мс):

1. `hotkey → Ready` — от приёма toggle демоном до `event=ready`.
2. `hotkey → first interim` — до первого `event=interim`.
3. `stop → paste_sent` — от toggle в RECORDING до `deliver paste_sent`.
4. Фоновое: задержка `ALSA read → TX write` (должна быть < 5 мс),
   число WS-оборотов poll-цикла, CPU/RSS сессии, `dropped`.

Без P0 (инструментирование) любые оптимизации — гадание: journald даёт
точность 1 с, p50/p95 не сняты (`docs/perf-baseline.md` §2).

## 1. Карта горячего пути (по коду)

### A. Нажатие CTRL+SPACE → CONNECTING

| # | Шаг | Где | Вклад | Статус |
|---|---|---|---|---|
| A1 | Hyprland запускает новый процесс `blood_dictation --toggle`; connect, send 1 B, recv 1 B | `src/main.blood:83-105`, `~/.config/hypr/bindings.lua:96` | exec + connect, обычно единицы мс | ПОДТВЕРЖДЕНО по коду, цифры не сняты |
| A2 | Демон: `daemon_serve_toggle` вызывает `daemon_handle(.Toggle)` **до** ответа клиенту | `src/main.blood:203-231` | ответ `--toggle` ждёт весь блок A3 | ПОДТВЕРЖДЕНО |
| A3.1 | `FocusGuard.capture_target()` → `hyprctl activewindow -j` (подпроцесс) | `src/focus.blood:22-43`, `src/daemon.blood:286` | спавн процесса + IPC Hyprland; комментарий в коде: «~10–50 мс на вызов» | ПОДТВЕРЖДЕНО по коду, замером не подтверждено |
| A3.2 | `UiBridge.spawn` → `foot --app-id=... --tui` + **синхронное** ожидание attach до 500 мс | `src/uibridge.blood:93-145, 250-378`, `src/daemon.blood:13,289` | главный подозреваемый: холодный старт `foot` + Blood TUI + connect; на таймауте ровно 500 мс | ПОДТВЕРЖДЕНО по коду (потолок 500 мс), типичное значение — ГИПОТЕЗА |
| A3.3 | Только после A3.2: `MicSource.open` (`snd_pcm_open`+`set_params`+`snd_pcm_start`) | `src/daemon.blood:290-299`, `src/mic.blood:61-95` | PipeWire-alsa roundtrips; и всё это время микрофон не пишет | ПОДТВЕРЖДЕНО |
| A3.4 | `LiveTranscriber.start` (чистая сборка upgrade) | `src/daemon.blood:300-313` | дёшево | ПОДТВЕРЖДЕНО |
| A3.5 | `daemon_serve_toggle` отвечает байтом состояния | `src/main.blood:215-222` | задерживается на всё A3 | ПОДТВЕРЖДЕНО |

### B. CONNECTING → Ready

| # | Шаг | Где | Вклад | Статус |
|---|---|---|---|---|
| B1 | `daemon_establish()` блокирующе: `Dns.resolve` → `TrustStore.system()` (чтение/парсинг CA с диска **каждую сессию**) → `Net.connect(addrs[0], 443)` → `Socket.handshake` (TLS 1.3, дедлайн 15 с) | `src/main.blood:252-285` | DNS + диск + TCP RTT + TLS RTT(ы) + крипто; комментарий «~300 мс типично» не замерен; `addrs[0]` без fallback | ПОДТВЕРЖДЕНО по коду, доля — ГИПОТЕЗА |
| B2 | Блокирующая запись HTTP upgrade `write_all` (дедлайн 2 с) | `src/main.blood:306-314` | RTT + возможный блок | ПОДТВЕРЖДЕНО |
| B3 | Всё время B1–B2 демон **не в poll-цикле**: toggle/сигналы/ALSA не обслуживаются; второй CTRL+SPACE ждёт в backlog, ALSA-буфер может переполниться (xrun/потеря первых слов) | `src/main.blood:290-333` | побочный эффект «блокирования пробела» и риск xrun | ПОДТВЕРЖДЕНО по коду; живой симптом — ГИПОТЕЗА |
| B4 | Poll-цикл: 101 → `Opened` → setup в tx, затем ожидание `setupComplete` через **poll-слайс 25 мс + WS-probe 30 мс** (fd сокета не в poller'е демона, `http.Socket` владеет своим) | `src/main.blood:14,21,345-474` | до ~55 мс локальной задержки на каждый ответ и на выливку TX; 2 ответа сервера до Ready | ПОДТВЕРЖДЕНО по коду |

### C. RECORDING → interim и отправка PCM

| # | Шаг | Где | Вклад | Статус |
|---|---|---|---|---|
| C1 | Чтение ALSA кусками 3200 B = 100 мс (blocking `snd_pcm_readi`) | `src/mic.blood:97-113,178-190`, `contract.blood` | до 100 мс квантование первого звука и хвоста | ПОДТВЕРЖДЕНО (SPEC §6) |
| C2 | После чтения ALSA: `push_pcm` → `live_drain` собирает tx, но запись в сокет идёт **только после WS-probe** (который может ждать до 30 мс) | `src/main.blood:409-493` | каждый исходящий кадр +до 30 мс | ПОДТВЕРЖДЕНО по коду |
| C3 | Pre-roll: в Connecting кадры копятся в `ChunkQueue` (20 слотов = 2 с, drop-oldest) | `src/live.blood:480-488`, `src/mic.blood:17-18` | если блокирующий B1 длится >2 с, первые слова теряются; сейчас ALSA до Ready вообще не читается | ПОДТВЕРЖДЕНО по коду |

### D. Stop → вставка

| # | Шаг | Где | Вклад | Статус |
|---|---|---|---|---|
| D1 | Toggle в RECORDING → `activityEnd` в очередь, close ALSA; отправка `activityEnd` ждёт следующего poll+probe (до ~55 мс) | `src/daemon.blood:455-463`, `src/main.blood:409-493` | +до 55 мс | ПОДТВЕРЖДЕНО по коду |
| D2 | `Final` → `Sink.deliver` синхронно в poll-цикле: `wl-copy` + `wait_within(400ms)` + detach | `src/deliver.blood:26-62` | спавн + ожидание; типично мало | ПОДТВЕРЖДЕНО, цифры не сняты |
| D3 | Подтверждение буфера: **плотный цикл** `wl-paste` до 800 мс (каждый вызов — новый процесс, до 400 мс; без паузы между попытками) | `src/deliver.blood:64-75,106-117` | fork-шторм при задержке владения; хвост до 800 мс | ПОДТВЕРЖДЕНО по коду |
| D4 | `FocusGuard.restore`: цикл до 300 мс, каждая итерация = 2 подпроцесса (`hyprctl eval` + `hyprctl activewindow -j`), повторный eval даже при успехе | `src/focus.blood:45-77` | «hyprctl-спам 10–50 мс на вызов» по комментарию; хвост до 300 мс+ | ПОДТВЕРЖДЕНО по коду |
| D5 | `wtype -M ctrl v` (Process.run) | `src/deliver.blood:82-91` | спавн+выход | ПОДТВЕРЖДЕНО |
| D6 | TUI получает `Close` и выходит; его poll-таймаут 50 мс + троттл ≤10 Гц | `src/ui.blood:203-263` | окно OSD висит ещё до ~100 мс | ПОДТВЕРЖДЕНО по коду |

## 2. Приоритеты

### P0. Инструментирование (обязательно первым)

1. Ввести helper `perf_log(stage, dt_ms)` в `main.blood`/`deliver.blood` с
   `std.sys.Clock.now()` (монотонные ns) на отметках:
   `toggle_recv`, `focus_captured`, `tui_spawned`, `tui_attached`, `mic_open`,
   `dns_done`, `trust_done`, `tcp_connected`, `tls_done`, `upgrade_sent`,
   `ws_101`, `ready`, `first_interim`, `stop_recv`, `final_recv`,
   `copy_ok`, `clipboard_owned`, `focus_restored`, `paste_sent`, `close`.
   Без URL/ключа; формат `perf stage=<имя> dt_ms=<n>`.
2. Прогнать серийный живой стенд: 15–20 сессий на null-sink (`phrase10s.wav`,
   `docs/perf-baseline.md` §2) с возвратом default source на
   `alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback`.
   Снять p50/p95 каждого отрезка, зафиксировать в `docs/perf-baseline.md`.
3. **Критерий выхода P0**: для каждого пункта §1 есть измеренная доля (или
   явно помечено «не измерено»); выбран следующий шаг по фактическим числам.

Ожидаемый главный вклад по косвенным данным: A3.2 (foot/TUI, до 500 мс) и
B1/B4 (сеть + poll/probe). Но до замера это ГИПОТЕЗА.

### P1. Низкорисковые правки (не меняют архитектуру сессии)

| Шаг | Что | Файлы | Ожидаемый эффект | Риск/проверка |
|---|---|---|---|---|
| P1.1 | **Не ждать attach TUI в `spawn`**: spawn запускает `foot` и сразу возвращает `Detached { listen_fd }`; ленивый attach уже реализован (`ui_lazy_attach`, очередь до attach есть) | `src/uibridge.blood` | убирает до 500 мс блокировки с пути старта (A3.2) | TUI отстаёт на кадр-два до attach; обновлять `snap_state` при смене состояния, чтобы снапшот не показывал CONNECTING во время RECORDING; тесты uibridge |
| P1.2 | **Переставить порядок в `daemon_idle_effects`**: `MicSource.open` первым (микрофон начинает писать в буфер), затем `capture_target`, затем `UiBridge.spawn` без ожидания, затем `start` | `src/daemon.blood:278-317` | первые слова гарантированно захвачены; TUI и сеть не задерживают микрофон | поведение машины состояний не меняется; тесты daemon |
| P1.3 | **Кэш tls.Client/TrustStore и DNS** в демоне: `TrustStore.system()` один раз при старте демона (или при первой сессии) и переиспользовать `tls.Client` через `tls.io.Handshake.from_client`; `Dns.resolve` кэшировать с TTL и перебирать все адреса | `src/main.blood:252-285` | убирает диск+парсинг CA и DNS из критического пути каждой сессии (B1) | ключ не кэшировать в логах; при смене сети — сброс кэша по ошибке connect; тесты на стаб-подписи не ломать |
| P1.4 | **Уменьшить `POLL_SLICE_MS` и `WS_PROBE_WAIT_NS`** после замера: напр. 5 мс / 2–5 мс; отдельно **писать TX до probe**, а не после (сейчас аудио ждёт probe) | `src/main.blood:14,21,409-493` | срезает десятки мс с каждого WS-обмена и TX-кадра (B4, C2, D1) | `Socket.read` с дедлайном `now+мал` проверяет готовность через внутренний poller; нулевой дедлайн НЕ работает (комментарий в main.blood:16-20); измерить CPU wakeups; тесты |
| P1.5 | **Убрать плотный цикл `wl-paste`**: пауза 5–10 мс между попытками (или один wait на событие) вместо мгновенного переспавна | `src/deliver.blood:69-75` | меньше fork-шторма и CPU, без роста хвоста | не ослаблять проверку `clipboard_owned` (guard от потери текста); тест таймаута |
| P1.6 | **FocusGuard.restore**: первый eval → подтверждение; повторный eval только если фокус не подтверждён; заменить `hyprctl`-подпроцессы на прямое Unix-сокет IPC Hyprland (`j/activewindow`, `eval ...`) либо оставить один подтверждающий вызов на итерацию | `src/focus.blood` | срезает 2 спавна/итерацию и хвост до 300 мс (D4) | прямое IPC — ГИПОТЕЗА до проверки на Hyprland 0.56 Lua; обязательна проверка `focus_restored=true` живым прогоном; не ослаблять подтверждение |
| P1.7 | **TUI Close**: уменьшить poll-таймаут UI с 50 мс до ~10–15 мс (ожидание readable всё равно мгновенное) | `src/ui.blood:207` | быстрее исчезает OSD и снимается окно | не менять троттл 10 Гц; ui-тесты |

### P2. Архитектурные правки (только после P0/P1 и решения пользователя)

1. **Неблокирующий транспорт вместо `daemon_establish`**: `Net.connect_start`
   (`std.os.TcpConnectStart.Connected/InProgress`) → poll writable в общем
   poller'е → `tls.io.Handshake.client_manual` + `Handshake.advance` (или
   `drive`) по readable/writable → `http.Socket.from_tls`. Дизайн:
   `Daemon`/сессия получает фазу установления внутри общего poll-цикла, а не
   блокирует его. Выигрыш: toggle/сигналы/ALSA обслуживаются всё время
   подключения, второй CTRL+SPACE отменяет CONNECTING сразу; pre-roll
   читается в очередь без xrun. Внимание: меняет архитектуру `daemon_session`
   и обработку CONNECTING — только по явному решению пользователя.
2. **Переиспользование TUI-окна** (не убивать `foot` после каждой сессии, а
   прятать/показывать) либо предзапуск TUI при простое демона. Убирает
   холодный старт foot из критического пути. Требует проработки
   `no_focus`/OSD и закрытия окна.
3. **Предподключение/прогрев**: держать TCP/TLS-соединение тёплым к моменту
   toggle (не отправляя upgrade до нажатия). Экономит TCP+TLS RTT на старте.
   Риски: серверные idle-таймауты, «не более одной сессии» и «один toggle =
   один транспорт» в SPEC — согласовать с пользователем.

### P3. Отложенные варианты (меняют SPEC/поведение — только по решению)

- Уменьшить размер PCM-кадра со 100 мс (3200 B) до 20–40 мс для снижения
  квантования первого звука и хвоста финала — требует правки SPEC §6 и
  пересборки contract-тестов.
- Отправка аудио до `Ready` — запрещено протоколом (инвариант PLAN).
- `SMART` → `VERBATIM` — вопрос качества, не скорости; вне этого плана.

## 3. Чего НЕ делать

- Не убирать проверки `clipboard_owned`, подтверждения фокуса и guard'ы
  ради «скорости» (правило «не чинить удалением логики»).
- Не менять `SPEC.md`/`PLAN.md`, `SMART`, хоткей и протокол без явного
  решения пользователя.
- Не логировать `GEMINI_API_KEY`, URL и содержимое транскрипта в perf-логах.
- Не оставлять систему с тестовым `default source` (возврат на
  `alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback`).

## 4. Проверка после каждого шага

```bash
blood check && blood lint && blood test && blood build -o blood_dictation
systemctl --user restart blood-dictation
# серийный живой прогон на null-sink (15–20 сессий), затем p50/p95 из journal
journalctl --user -u blood-dictation --no-pager | grep -E 'perf |session end'
```

Критерий успеха этапа: p50/p95 `hotkey→ready`, `hotkey→interim`,
`stop→paste_sent` сняты до/после, ускорение подтверждено числом, 51/51
тестов (или +новые) зелёные, `dropped=0` в живом прогоне.

## 4a. Статус выполнения (2026-12-27)

Сделано и проверено (`blood check`, `blood lint` exit 0, `blood test` 58/58,
`blood build`): P0-метки `perf stage=...`; P1.1 (async TUI spawn), P1.2 (mic
первым), P1.4 (5 мс/2 мс), P1.5 (пауза wl-paste), P1.6 (focus: проверка до
eval), P1.7 (UI poll 10 мс); плюс ранний `tick`/`state` для OSD, мгновенное
закрытие OSD на stop/отмене, reap зомби, трей-retry, расширенный фильтр
ассистентских ответов. Числа — `docs/perf-baseline.md` §5.
Не сделано: P2 (неблокирующий handshake/тёплый TUI), P3. Сделано дополнительно
(2026-12-27): тёплое предподключение TCP/TLS в IDLE (`warm=true`, `hotkey→Ready`
313–513 мс, см. `docs/perf-baseline.md` §7) и трей на Blood (`tray/`, RSS
2.4 МиБ вместо 28.5 МиБ). Также сделан резидентный OSD-плагин Omarchy shell
(`deploy/omarchy-plugin/blood-dictation/`, +4.1 МиБ PSS shell только на время
показа вместо процесса ~47 МБ на сессию; см. `docs/perf-baseline.md` §8).

## 5. Открытые вопросы к пользователю (до P2/P3)

1. Разрешаешь ли менять `daemon_establish` на неблокирующий handshake в
   poll-цикле (меняет архитектуру сессии)?
2. Можно ли держать TUI-окно/процесс тёплым между сессиями (или оставить
   холодный `foot` на каждую сессию, но без блокировки `spawn`)?
3. Допустимо ли менять размер PCM-кадра (100 мс → меньше) с правкой SPEC §6?
4. Ок ли увеличить частоту poll-слайса (больше пробуждений CPU в сессии) для
   снижения задержки?
