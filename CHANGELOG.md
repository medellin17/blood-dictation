# Changelog

## 2026-12-27 — миграция Blood v0.0.23 → v0.0.25

- Тулчейн `0.0.25` установлен рядом с `0.0.23`; на время миграции глобальный
  `~/.blood/default` не менялся. После приёмки ветка влита в `master`,
  `~/.blood/default` переключён на `0.0.25`, тулчейн `0.0.23` удалён.
- Пин проекта: `toolchain: "0.0.25"` в `package.blood`; `blood pkg update`
  перевёл `http`/`tui`/`audio` (и транзитивные пакеты) на тег `v0.0.25`
  в `package.lock` (commit `427981f4`).
- `blood rewrite --to 0.0.24 --from 0.0.23 --apply --allow-dirty`: 0 файлов
  изменено, 43 заметки (ложные срабатывания на методах `close`/`send`/`clear`;
  `http.Pool` в коде нет). Правила `0.0.25` — 0 изменений. Ручных правок
  кода, протокола и поведения не потребовалось.
- Проверки: `blood check` ok, `blood lint` exit 0 (7 advice, 0 warning),
  `blood test` 58/58 passed, `blood build -o blood_dictation` ok.
- Живой null-sink прогон: OSD (карточка, текст, волна, таймер), вставка в
  GTK4-приёмник, буфер `wl-paste`, отмена `--cancel` без вставки/изменения
  буфера. Перф: `toggle_handle 13 мс`, `est_tls 215 мс`,
  `hotkey→Ready 543 мс`, `stop→paste 34 мс` — в пределах ориентира v0.0.23.
  Default source восстановлен, null-sink выгружен, зависших процессов нет.

## 2026-12-27 — OSD-оверлей в стиле Handy (GTK4 layer-shell)

- Живой OSD заменён с `foot`-терминала на нативный оверлей
  `deploy/blood-overlay.py` (GTK4 + gtk4-layer-shell + cairo, слой overlay,
  снизу по центру, keyboard_mode none — фокус не забирает).
- Вид как у Handy, цвета — наши (из темы Omarchy `colors.toml`): скруглённая
  карточка-пилюля; строка 40px: пульсирующая точка, 9-столбиковая волна по
  реальному RMS микрофона (`pcm_level_rms` → кадр `'L'`), таймер, ✕.
  Раскрытие в панель 392px с текущей фразой курсивом (кап 64px), мигающая
  каретка; компактная пилюля 184px (216px в работе «Расшифровка…»).
  Ошибка — карточка-уведомление красным текстом.
- Протокол OSD: новый кадр `'L'` (RMS 0..255, 2 байта); `UiBridge.level`;
  парсер в `ui.blood` (legacy `--tui`/тесты) и в оверлее.
- Крестик ✕ работает: клик (с hover-подсветкой) шлёт `CANCEL_BYTE 0x02` в
  основной сокет → новый `DaemonEvent.Cancel` → тихая отмена из CONNECTING /
  RECORDING / FINALIZING в IDLE без вставки/ошибки, OSD закрывается.
  Добавлен CLI `blood_dictation --cancel`.
- Legacy-рендер `ui.blood` / `foot --tui` оставлен для отладки и тестов.
- Тесты: `58/58` (level-RMS, пути к скрипту оверлея, кадр `'L'`, отмена в
  таблице переходов и handle-тесты отмены в RECORDING/FINALIZING).

## 2026-12-27 — скорость, стабильность, буфер обмена

- TUI больше не блокирует старт: `UiBridge.spawn` без ожидания attach;
  `tick`/`state` дают снапшот и обновление состояния сразу; OSD закрывается
  мгновенно на стоп/отмену.
- Микрофон открывается первым (до `hyprctl`/TUI/сети); `POLL_SLICE_MS` 5 мс,
  `WS_PROBE_WAIT_NS` 2 мс; `FocusGuard.restore` без лишнего `hyprctl eval`;
  пауза 8 мс между `wl-paste`-попытками.
- Доставка: текст всегда копируется в буфер (`Sink.copy`), в т.ч. без целевого
  окна; `wtype -m ctrl`; `wtype -M ctrl v -m ctrl`.
- Фильтры: `live_is_assistant_refusal` расширен; `live_is_non_speech` отсекает
  эмодзи/знаки без букв (`👁`, `👀`).
- Исправлен вечный busy-loop reap (`waitpid(-1, WNOHANG)` вместо
  `wait_no_reap`), зомби `foot` пожинаются.
- Трей: retry регистрации у StatusNotifierWatcher и перерегистрация при
  рестарте вотчера.
- Перф-метки `perf stage=...` и обновление документации (README, ARCHITECTURE,
  OPERATIONS, INDEX, ADR, knowledge, perf-доки).
