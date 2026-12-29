# План: реплей записанного PCM при 1011 (high demand)

Дата: 2026-12-29. Не меняет `SPEC.md`/`PLAN.md` (инвариант 8).

## Проблема

`gemini-transcribe-live-1` закрывает WS с `1011 reason=This model is currently
experiencing high demand...` в случайный момент (зафиксировано 18:16:44,
18:36:53, 18:37:00). Аудио уже ушло в закрытый сокет, `LiveTranscriber.doc`
может быть пустым → пользователю приходится повторять фразу.

## Architecture

- **Владелец буфера:** `daemon_session` (`src/main.blood`) держит
  `capture: Vec<u8>` с каждым PCM-куском (3200 B / 100 мс), прочитанным из
  ALSA, включая пре-ролл. Лимит `REPLAY_MAX_BYTES = 6_400_000` (200 с,
  ~6.4 МиБ); переполнение → отбрасывание новых кусков (не влияет на живую
  диктовку). Никакого нового состояния в `Daemon` и нового события PCM.
- **Источник кадров:** `priv enum PcmSource { Mic, Replay { offset: u64, next_ns: u64 } }`
  передаётся `mut`-бorrow в `daemon_session_attempts` / `daemon_session_attempt`.
  В `Mic` — существующий ALSA-fd + запись в `capture`; в `Replay` — ALSA-fd не
  регистрируется, кадры берутся из `capture` с пайсингом
  `REPLAY_STEP_NS = 40_000_000` (40 мс на 100 мс аудио, 2.5×), затем
  `daemon_handle(.Toggle)` (activityEnd + закрытие OSD).
- **Триггер:** `is_replayable_close(err, reason)` — `.Closed { code: 1011 }`
  (или `high demand` в reason) в `RECORDING`/`FINALIZING`, `capture` не пуст,
  `replayed == false`. На таком исходе `.Failed` **не** посылается (нет
  2-секундного error-dwell и ложной error-карточки): микрофон закрывается,
  цикл возвращает `AttemptEnd.Replay`, журнал пишет
  `event=replay trigger=1011 captured=<bytes>`.
- **Переход состояния:** новое событие `DaemonEvent.Replay` в таблице
  `daemon_next`: `RECORDING + Replay → CONNECTING`,
  `FINALIZING + Replay → CONNECTING`; эффект `daemon_begin_replay` вызывает
  `LiveTranscriber.start` (сброс очереди/текста, новый nonce), закрывает
  микрофон, сбрасывает `connect_deadline_ns` и `retries_left`, **сохраняет
  `target_addr`**. OSD на время реплея остаётся закрытым (stop уже закрыл его);
  при отказе реплея `UiBridge.error()` переоткрывает резидентный OSD.
- **Повторная попытка:** реплей запускается один раз за сессию (`replayed =
  true`). Если реплей тоже упал с 1011 → обычный error-путь (вставка последнего
  `inputTranscription`, если есть). При `.Restart` в `CONNECTING` во время
  реплея курсор `offset` сбрасывается в 0.
- **Доставка:** та же `Sink.deliver(text, target_addr)` по завершении реплея
  (`event=final` / `FinalizeTimeout`), без нового кода вставки.

## Инварианты и риски

1. Ключ не попадает в логи (`log_sanitize_reason` для `reason=`); `event=replay`
   логирует только размер буфера.
2. `replayed` ограничивает число реплеев одним, цикл не может зациклиться.
3. `REPLAY_MAX_BYTES` ограничивает память; при 200 с буфер занимает 6.4 МиБ.
4. Пайсинг 2.5× — компромисс между скоростью и качеством transcribe-live;
   проверяется живым null-sink прогоном, при галлюцинациях/отказах снижается
   до 2× или 1×.
5. Если 1011 пришёл до первого PCM-куска (в `CONNECTING`), реплея нет —
   работает существующий авто-retry×1.

## Проверка

- `blood check && blood lint && blood test` (новые тесты: `is_replayable_close`,
  `daemon_next(.Recording/.Finalizing, .Replay)`, эффект `daemon_begin_replay`
  сохраняет target и закрывает mic).
- Сборка, перезапуск `blood-dictation`.
- Живой реплей проверяется на следующем естественном `1011 high demand`
  по паре строк `event=replay trigger=1011 captured=...` → `event=final` /
  `deliver paste_sent`; искусственная инъекция 1011 в боевой путь не
  добавлялась.
