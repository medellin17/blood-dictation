# Changelog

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
