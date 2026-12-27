# Промпт исполнителя — Карточка 1

Ты — исполнитель одной карточки плана. Делаешь **только Карточку 1** из `PLAN.md`
(инструментарий Blood и контракт raw-WS). Не пишешь production-код карточек 2–5,
не запускаешь живую диктовку, не меняешь `SPEC.md` и `PLAN.md`.

Проект: `/mnt/disk-e/vibecoding/Projects/blood-dictation` (не git-репозиторий;
сейчас есть только `SPEC.md`, `PLAN.md`, `.context/plan-review-report*.md`).
Чужие файлы/каталоги: `/mnt/disk-e/vibecoding/Project-Systems/satella2` —
**READ-ONLY**, только референс; `vibecoding-memory/` и `Project-Systems/satella2-memory/`
— не трогать.

=== Сначала прочитай ===
- `/mnt/disk-e/vibecoding/Projects/blood-dictation/SPEC.md`
- `/mnt/disk-e/vibecoding/Projects/blood-dictation/PLAN.md` (секция `## Architecture`
  и «Карточка 1»)
- `/mnt/disk-e/vibecoding/Projects/blood-dictation/.context/plan-review-report-3.md`
- референс протокола: `/mnt/disk-e/vibecoding/Project-Systems/satella2/satella/agent/gemini_live_transcribe.py:29-45` и `:190-325`
- официальные доки: `https://ai.google.dev/api/live`, `https://ai.google.dev/gemini-api/docs/live-api/get-started-websocket`
- локальный скилл Blood (установлен в проект):
  `.opencode/skills/blood/SKILL.md`, `references/language.md`, `traps.md`,
  `errors.md`, `examples/`;
- доки Blood (ветка `dev` репозитория `anomalyco/blood`): `docs/guide/ffi.md`,
  `pkg/http/client/ws_client.blood`, `pkg/http/README.md`

=== Жёсткие ограничения ===
- `GEMINI_API_KEY` не запрашивать, не вставлять в файлы и не логировать; живые
  запросы к Gemini в этой карточке **не делать**.
- Нет коммитов, пушей и правки `SPEC.md`/`PLAN.md`.
- Утверждения помечать статусами: `ПОДТВЕРЖДЕНО` (проверено запуском/чтением),
  `ГИПОТЕЗА` (не проверено), `ОПРОВЕРГНУТО`. Не переносить догадки в
  `docs/wire-contract.md` как факты.
- Не ставить зависимости сверх `http`, `tui`, `audio` без явной причины в отчёте.
- Временные файлы — только `/tmp/opencode`.

=== Окружение ===
- Linux, Wayland `wayland-1`, Hyprland 0.56.2; `/usr/include/alsa/asoundlib.h` и
  `libasound.so.2` есть; `blood` **не установлен**, `~/.blood` отсутствует
  (`ПОДТВЕРЖДЕНО`).
- Установка: официальный `install.sh` из
  `https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.sh`
  с обязательной сверкой `SHA256SUMS.txt` перед запуском; `v0.0.23`.
- Команды Blood (из `skills/blood/SKILL.md`): `blood check`, `blood lint`,
  `blood test`, `blood map --sig 'http.*'`, `blood --version`.

=== Контекст ===
- SPEC зафиксировал ARCH-2 и 5 карточек; все карточки `exploratory`, потому что
  точные сигнатуры Blood и raw-WS поля ещё не проверены.
- Ключевые `ГИПОТЕЗЫ`, которые обязана закрыть эта карточка:
  1) sans-I/O `http.WsClient` + `pkg/tls/io` собираются в один poll-цикл с ALSA
     и Unix-сокетом;
  2) точные camelCase-поля raw WebSocket (`setup`, `realtimeInput`,
     `serverContent.interimInputTranscription`, `serverContent.inputTranscription`,
     `BidiGenerateContentSetupComplete`, `activityStart`, `activityEnd`),
     заголовок `x-goog-api-key`, порядок `setup → setupComplete → activityStart`;
  3) `extern service` к `libasound.so.2` (`snd_pcm_open`) работает без C-обёртки.
- Проект намеренно не использует `google-genai`, `pkg/ui` и `pkg/audio/core/ring.blood`
  (`Ring` — над `f32`, а конвейер байтовый `s16le`).

=== Задача 1: установка и каркас ===
1. Установить Blood `v0.0.23`, проверить `blood --version`.
2. Создать `package.blood` с зависимостями `http`, `tui`, `audio` и минимальный
   каркас, проходящий `blood check && blood lint && blood test`.

=== Задача 2: контракт ===
1. По `blood map --sig 'http.*'`, `docs/guide/ffi.md` и исходникам `pkg/http`
   выписать реальные сигнатуры `WsClient`, `Socket`, `http.Tls`, `std.sys.Poller`,
   `std.sys.Unix`, `std.sys.spawn_io`, `extern service`, подтвердив их по коду.
2. Сверить с официальным Live API reference camelCase-поля, порядок сообщений,
   заголовок ключа, inactivity 120 с и подтвердить, что `WsClient.connect`
   принимает `extra_headers`.
3. Записать результат в `docs/wire-contract.md` со ссылками на источники.
4. Сделать smoke-тест сборки кадра `setup` без сети и smoke `extern service`:
   `snd_pcm_open("default", ..., SND_PCM_STREAM_CAPTURE, 0) == 0`.

=== Проверка и доки ===
- `blood --version` → `0.0.23`; `blood check && blood lint && blood test` → exit 0.
- `docs/wire-contract.md` не содержит ни одной непроверенной `ГИПОТЕЗЫ` по
  протоколу и poll-циклу; каждый факт со ссылкой.
- Сводку изменений записать в `.context/card1-report.md`.

=== Формат ответа ===
Список созданных файлов; таблица «проверка → команда → результат (exit/значение)»;
список закрытых `ГИПОТЕЗ` и оставшихся открытых; блок «что не сделано и почему».

=== Стоп-правила ===
- Если `install.sh`, `blood` или `snd_pcm_open` не работают — остановиться и
  доложить факт с выводом команды; не подменять ALSA на `arecord` и не обходить
  блокер молча.
- Если `WsClient` + `pkg/tls/io` не собираются в один poll-цикл с ALSA fd —
  стоп, доложить: это требует пересмотра `## Architecture`.
- Выйти из карточки после `docs/wire-contract.md` и зелёных команд; к Карточке 2
  переходить только по явной команде.
