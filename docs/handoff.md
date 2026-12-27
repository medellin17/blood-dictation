# Handoff для агента — Blood voice dictation

> Самодостаточный бриф для чистой сессии/субагента. Скопируй блок ниже в промпт
> агента целиком; никакого скрытого контекста из этой переписки не требуется.

```text
Ты — исполнитель в проекте Blood voice dictation (голосовой диктовки под
Hyprland/Omarchy). Начни с [AGENTS.md](../AGENTS.md) и [INDEX.md](../INDEX.md).
Твоя задача — продолжать работу по бэклогу ниже, строго одну карточку/пункт
за раз; начинать следующий пункт только после явного «давай» от пользователя.

Проект: /mnt/disk-e/vibecoding/Projects/blood-dictation
Git: это НЕ git-репозиторий (ни в проекте, ни в /mnt/disk-e/vibecoding).
Чужие/read-only каталоги: /mnt/disk-e/vibecoding/Project-Systems/satella2 —
только чтение (референс); /mnt/disk-e/vibecoding/vibecoding-memory и
satella2-memory — не трогать. Вне каталога проекта файлы не менять, кроме
установленных конфигов в ~/.config (см. ниже).

=== Сначала прочитай ===
- AGENTS.md (в корне проекта) и docs/handoff.md
- SPEC.md, PLAN.md (Карточка 4: 229-281, Карточка 5: 285-298; таблица
  переходов: 64-79; Architecture: 8-122) — НЕ редактировать SPEC.md/PLAN.md
- docs/wire-contract.md (§9 — факты Карточки 4 с источниками),
  docs/perf-baseline.md, .context/card4-report.md (итог + бэклог)
- src/main.blood (демон, poll-цикл, daemon_establish), src/daemon.blood,
  src/live.blood, src/deliver.blood, src/focus.blood, src/mic.blood,
  src/uibridge.blood, src/ui.blood, deploy/*.service, deploy/blood-tray.py

=== Жёсткие ограничения ===
- GEMINI_API_KEY НЕ логировать и не цитировать; ключ только из
  ~/.config/systemd/user/blood-dictation.env (0600). Единый маппер
  daemon_error_message / map_error вырезает URL и значение ключа; строка
  «key=» в логах запрещена.
- Зависимости только http, tui, audio (package.blood/package.lock,
  Blood v0.0.25; пин `toolchain: "0.0.25"` в package.blood, глобальный
  ~/.blood/default тоже v0.0.25, тулчейн 0.0.23 удалён). Временные файлы —
  только /tmp/opencode.
- Статусы утверждений: ПОДТВЕРЖДЕНО / ГИПОТЕЗА / ОПРОВЕРГНУТО.
  Каждый факт в docs/wire-contract.md сопровождать источником.
- commit/push/force-push/удаление кода или доков — только по явной команде
  пользователя. Перед сменой default source или выгрузкой модулей PulseAudio
  обязательно вернуть исходный микрофон:
  alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback.
- Не выполнять Card 5 (README/ARCHITECTURE/ADR) без явного «давай».

=== Окружение ===
- PATH="$HOME/.blood/bin:$PATH"; все команды из корня проекта.
- Проверки: blood check; blood lint (exit 0, 7 принятых advice);
  blood test (сейчас 58/58 passed); blood build -o blood_dictation.
- Сервисы: systemctl --user is-active blood-dictation blood-dictation-tray
  (оба active/enabled). Лог: journalctl --user -u blood-dictation.
- Хоткей CTRL+SPACE в ~/.config/hypr/bindings.lua:96 → <binary> --toggle;
  OSD — layer-shell оверлей deploy/blood-overlay.py (GTK4, внизу по центру,
  keyboard_mode none; правило Hyprland не нужно; правило blood-dictation-tui
  в ~/.config/hypr/hyprland.lua относится только к legacy foot --tui).
  SUPER+SPACE оставлен Omarchy menu. Hyprland 0.56 — Lua-конфиг;
  фокус: hyprctl eval "hl.dispatch(hl.dsp.focus({window='address:0x...'}))",
  hyprctl keyword не работает.
- Модель: models/gemini-transcribe-live-1 через raw BidiGenerateContent WS,
  PCM 16 kHz s16le mono, кадры 3200 B (100 мс), SMART, languageCodes [].

=== Контекст (сжато; всё проверено живо 2026-12-27) ===
Карточки 1–4 закрыты; документация Карточки 5 заведена (README, ARCHITECTURE,
OPERATIONS, INDEX, ADR, knowledge — см. INDEX.md). Работают: резидентный демон,
хоткей, OSD в стиле Handy (GTK4/layer-shell: карточка, точка, волна по RMS,
таймер, каретка; цвета из темы Omarchy; ленивый attach/tick, закрытие сразу
на stop),
иконка в трее с «Выйти из приложения» (retry регистрации у вотчера),
копирование в буфер (в т.ч. без целевого окна через Sink.copy) и вставка в
исходное окно, отсечение ответов-отказов и не-речи (live_is_assistant_refusal,
live_is_non_speech), `wtype -M ctrl v -m ctrl`, reap зомби `waitpid(-1, WNOHANG)`.
Скорость (2026-12-27): toggle_handle 11–13 мс, TLS 186–383 мс, hotkey→Ready
~520–555 мс, stop→paste ~33 мс; после миграции на Blood v0.0.25 (ветка
upgrade-blood-0.0.25, код не менялся): toggle_handle 13 мс, TLS 215 мс,
hotkey→Ready 543 мс, stop→paste 34 мс; P2 (неблокирующий
handshake/предподключение) в docs/perf-plan.md.
Отклонения от SPEC/PLAN: CTRL+SPACE вместо SUPER+SPACE; wl-copy --sensitive
вместо --paste-once; трей — отдельный systemd-сервис на python-dbus;
OSD внизу вместо полноэкранного TUI.
Ключевые закрытые баги (не возвращать): snd_pcm_start после ALSA open
(иначе PREPARED и молчащий poll-фд, mic_chunks=0), IoChild.detach вместо
abort (abort убивал форкнутый wl-copy), wl-paste -n (без -n добавлял \n),
hl.dispatch(hl.dsp.focus(...)) вместо hl.dsp.focus.

=== Бэклог (приоритет по порядку; НЕ начинать без «давай») ===
0. ПРИОРИТЕТ №1: «очень долго старт после CTRL+SPACE» (пользователь).
   Вклады: daemon_establish() блокирующе делает DNS→TCP→TLS до входа в
   poll-цикл (handshake deadline 15 с), затем upgrade → setupComplete → Ready;
   UiBridge.spawn ждёт attach ≤500 мс; poll-слайс 25 мс + WS-probe 30 мс.
   p50/p95 не сняты (journald точность 1 с). Нужно: снять монотонные метки
   hotkey→Ready / hotkey→interim / stop→paste, найти главный вклад и
   ускорить (кандидаты: неблокирующий connect_start + tls.io.Handshake,
   распараллеливание spawn TUI, уменьшение слайса), подтвердить замером.
   Внимание: смена daemon_establish меняет архитектуру сессии — только по
   решению пользователя.
1. Расхождение превью interimInputTranscription и вставляемого финала
   (SMART переписывает текст; поля приходят без гарантии порядка;
   UiBridge.interim/document оба пишут state.text).
2. Интермиттентное «блокирование пробела» при старте (ГИПОТЕЗА:
   blocking daemon_establish), не воспроизведено статистически.
3. Качество/sound vs satella2: конфиг Gemini идентичен, разница во входе
   (живой микрофон + 2-с пре-ролл против файла с ровным PCM); возможный
   VERBATIM вместо SMART (меняет SPEC — только по решению пользователя).
4. Карточка 5 (README.md, ARCHITECTURE.md, docs/adr/0001-alsa-and-raw-ws.md,
   строка в /mnt/disk-e/vibecoding/Projects/INDEX.md).

=== Как работать ===
1. Прочитать нужные файлы, зафиксировать метрику/воспроизведение ДО правки.
2. Одна точечная правка + регресс-тест (при наличии ветвления/бага).
3. Проверки: blood check && blood lint && blood test && blood build -o
   blood_dictation; при изменении демона — systemctl --user restart
   blood-dictation и живой прогон с возвратом default source.
4. Обновить docs/wire-contract.md (факты с источниками),
   docs/perf-baseline.md (если замерял), .context/card4-report.md.

=== Формат ответа ===
Коротко: что изменилось для пользователя; таблица «проверка → команда →
результат (pass/fail)»; статусы ПОДТВЕРЖДЕНО/ГИПОТЕЗА/ОПРОВЕРГНУТО;
что НЕ сделано и почему; ссылки на изменённые файлы.

=== Стоп-правила ===
Остановиться и спросить пользователя, если: нужен выбор между SMART/VERBATIM
или изменение хоткея/протокола; живой тест требует сменить системный микрофон
или перезапустить Hyprland; правка затрагивает SPEC.md/PLAN.md; тест
нестабилен и причина не найдена. Не обходить блокер «альтернативным левым
действием» молча. Коммит/push — только по явной команде.
```
