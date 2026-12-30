# Handoff для агента — Blood voice dictation

> Самодостаточный бриф для чистой сессии/субагента. Актуализирован 2026-12-27
> после `e770444` (тёплый транспорт, трей на Blood, резидентный OSD).

```text
Ты — исполнитель в проекте Blood voice dictation (голосовой диктовки под
Hyprland/Omarchy). Начни с [AGENTS.md](../AGENTS.md) и [INDEX.md](../INDEX.md).

Проект: /mnt/disk-e/vibecoding/Projects/blood-dictation
Git: это git-репозиторий (ветка master, origin GitHub medellin17/blood-dictation);
коммиты/пуш — только по явной команде пользователя.
Чужие/read-only каталоги: /mnt/disk-e/vibecoding/Project-Systems/satella2 —
только чтение; /mnt/disk-e/vibecoding/vibecoding-memory и satella2-memory —
не трогать. Правки вне проекта — только по явной нужде (systemd-юниты в
~/.config/systemd/user, плагин/настройки Omarchy в ~/.config/omarchy).

=== Сначала прочитай ===
- AGENTS.md, docs/handoff.md, INDEX.md
- SPEC.md, PLAN.md (НЕ редактировать без явной команды)
- ARCHITECTURE.md, OPERATIONS.md, SYSTEM_INVARIANTS.md
- docs/perf-baseline.md (замеры, §7 warm, §8 резидентный OSD),
  docs/perf-plan.md, docs/wire-contract.md (§9.9 — актуальное состояние)
- src/main.blood, src/uibridge.blood, src/daemon.blood, src/live.blood,
  src/mic.blood, src/deliver.blood, src/focus.blood
- tray/ (Blood-трей), deploy/omarchy-plugin/blood-dictation/ (Quickshell OSD),
  deploy/native-osd/ (нативный fallback), deploy/*.service

=== Жёсткие ограничения ===
- GEMINI_API_KEY не логировать/не цитировать; только из
  ~/.config/systemd/user/blood-dictation.env (0600). В логах нет `key=`/URL/
  текста транскрипта.
- Стек: Blood v0.0.25 (пин в package.blood), корневые зависимости http, tui,
  audio; `tray/` — отдельный пакет без внешних зависимостей. Временные файлы —
  /tmp/opencode.
- Статусы утверждений: ПОДТВЕРЖДЕНО / ГИПОТЕЗА / ОПРОВЕРГНУТО; факты в
  docs/wire-contract.md — с источником.
- Тестовый микрофон-риг (null sink) ОБЯЗАТЕЛЬНО возвращает default source:
  `alsa_input.usb-C-Media_Electronics_Inc._USB_Audio_Device-00.mono-fallback`;
  не гонять реальный микрофон в тишине (ассистентские вставки).
- SPEC.md/PLAN.md — только по явной команде; commit/push — только по явной.

=== Окружение и команды ===
export PATH="$HOME/.blood/bin:$PATH"
cd /mnt/disk-e/vibecoding/Projects/blood-dictation
blood check && blood lint && blood test && blood build -o blood_dictation
(cd tray && blood check && blood lint && blood test && blood build -o ../blood_tray)
systemctl --user is-active blood-dictation blood-dictation-tray
journalctl --user -u blood-dictation --no-pager
Ожидаемо: корень check ok, lint 0 warning, test 58/58; tray 4/4; сборка ok.

=== Текущее состояние (ПОДТВЕРЖДЕНО) ===
- Демон: ALSA 16 kHz s16le mono, кадры 3200 B (100 мс), raw BidiGenerateContent
  к gemini-transcribe-live-1 (SMART, languageCodes []); состояния
  IDLE/CONNECTING/RECORDING/FINALIZING; доставка wl-copy --sensitive → фокус →
  wtype -M ctrl v; пустой финал/отказ/не-речь не вставляются.
- Тёплый транспорт: в IDLE держится TCP+TLS-сокет к Gemini (probe 0.2 мс на
  toggle, refresh после сессии и раз в 45 с, fallback daemon_establish);
  `perf stage=transport warm=true dt_ms=0`, `hotkey→Ready` 313–513 мс (p50).
- Трей: `blood_tray` на Blood (tray/: свой D-Bus wire-кодек + SNI + dbusmenu),
  systemd-сервис blood-dictation-tray, RSS ~2.4 МиБ / PSS ~0.6 МиБ. Старый
  deploy/blood-tray.py — legacy, юнитом не используется.
- OSD: резидентный плагин Omarchy shell
  `deploy/omarchy-plugin/blood-dictation/` (id medellin17.blood-dictation;
  слинкован в ~/.config/omarchy/plugins/, включён в ~/.config/omarchy/shell.json).
  Слушает `$XDG_RUNTIME_DIR/blood-dictation-osd.sock`; демон UiBridge.spawn
  подключается первым и шлёт кадры S/I/D/E/L/C hex-строками построчно.
  Fallback — deploy/native-osd/blood-overlay (C99 layer-shell, процесса на
  сессию нет при живом плагине). Память: omarchy-shell +4.1 МиБ PSS только на время
  показа.
- Память демона: свежий ~8 МиБ RSS / ~4.9 МиБ PSS (с warm), после 5 сессий
  плато ~11.8 МиБ RSS / ~6.7 МиБ PSS (утечки нет; malloc_trim даёт ~0.4 МиБ —
  не используется). Трей: 2.4 МиБ RSS / 0.6 МиБ PSS.
- Хоткей CTRL+SPACE (~/.config/hypr/bindings.lua:96) → `blood_dictation --toggle`;
  SUPER+SPACE — Omarchy menu. OSD — layer overlay, keyboard none, низ по
  центру, отступ 67px; цвета из темы Omarchy/Commons.Color.
- Закрытые баги (не возвращать): snd_pcm_start после ALSA open; IoChild.detach
  вместо abort (иначе wl-copy убивается); wl-paste -n; фокус через
  hl.dispatch(hl.dsp.focus(...)); waitpid(-1, WNOHANG) вместо wait_no_reap;
  SNI Category = ApplicationStatus; Quickshell `av`-массив в D-Bus имеет
  выравнивание элемента 1 (не 8) — иначе bus рвёт соединение.

=== Бэклог / возможные следующие шаги (только по «давай») ===
1. Дальнейшее снижение RAM (приоритет пользователя — оперативка): убрать
   тёплый сокет (−~1.5–2 МиБ PSS, первый старт +~0.24 с) и/или слить трей в
   демон (−0.6 МиБ PSS, заметная переделка poll/D-Bus цикла).
2. Неблокирующий TLS-handshake в poll-цикле (fallback-путь и отмена в
   CONNECTING) — docs/perf-plan.md P2.
3. Убрать подпроцессы доставки (hyprctl IPC, wl-copy/wl-paste/wtype) —
   ускорение stop→paste (~34 мс) и меньше fork.
4. PCM-кадр 100 мс → 20–40 мс (требует правки SPEC §6 и contract-тестов).
5. Прочее из docs/handoff-бэклога: расхождение interim/final (SMART),
   VERBATIM vs SMART (только по решению пользователя).

=== Как работать ===
1. Прочитать нужные файлы; зафиксировать метрику/воспроизведение ДО правки.
2. Одна точечная правка + регресс-тест; при изменении демона — пересборка и
   `systemctl --user restart blood-dictation`; живой тест — null-sink с
   возвратом default source.
3. Проверки: корень и tray (check/lint/test/build); обновить
   docs/wire-contract.md (факты с источниками), docs/perf-baseline.md (замеры),
   CHANGELOG.md, при необходимости ARCHITECTURE/OPERATIONS/AGENTS.

=== Формат ответа ===
Коротко: что изменилось для пользователя; таблица «проверка → результат»;
статусы ПОДТВЕРЖДЕНО/ГИПОТЕЗА/ОПРОВЕРГНУТО; что НЕ сделано и почему; ссылки
на изменённые файлы.

=== Стоп-правила ===
Остановиться и спросить: выбор SMART/VERBATIM, изменение хоткея/протокола,
правка SPEC.md/PLAN.md, живой тест требует смены системного микрофона без
возврата, перезапуск Hyprland, нестабильный тест без найденной причины.
Коммит/push — только по явной команде.
```
