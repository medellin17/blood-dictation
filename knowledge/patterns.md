# Patterns & грабли проекта

append-only; дата + источник.

## 2026-12-27 — `wait_no_reap` ≠ reap
`std.sys.wait_no_reap(idtype, id, nohang)` использует WNOWAIT: только
сообщает о завершившемся ребёнке, не пожинает его. Для reap-цикла —
`std.sys.ProcSys.wait(-1, mut st, WNOHANG)`. Источник: `std.sig`, баг 11:47.

## 2026-12-27 — `std.sys.P_ALL` (0) для waitpid не годится
P_ALL — это idtype для waitid; `waitpid` ждёт `pid = -1`. Источник: `std.sig`,
исправление `src/main.blood`.

## 2026-12-27 — `wl-copy` в `own_group: true`: только `detach()`
`IoChild.abort()` шлёт `kill(-pgid)` и убивает форкнутого держателя буфера.
`detach()` закрывает пайпы и оставляет группу живой. Источник: `src/deliver.blood`.

## 2026-12-27 — `http.Socket.read` дедлайн
Нулевой/просроченный дедлайн истекает до проверки fd — не читает даже
буферизованное (`src/main.blood` комментарий). Рабочий probe — короткое окно
(2 мс) от свежего `Clock.now()`; fd сокета недоступен снаружи.

## 2026-12-27 — Hyprland 0.56 Lua
`hyprctl eval "hl.dsp.focus(...)"` отвечает ok, но не переносит фокус; нужно
`hl.dispatch(hl.dsp.focus({window='address:...'}))`. `hl.dsp.focus` сначала
проверять activewindow (TUI `no_focus` — фокус обычно уже на цели).

## 2026-12-27 — `wtype` и модификаторы
Man обещает авто-release модификаторов при выходе, но `-M ctrl` лучше закрывать
явным `-m ctrl`: иначе залипший Ctrl превращает каждый Space в CTRL+SPACE.
Проверка/сброс: `wtype -m ctrl`.

## 2026-12-27 — StatusNotifierItem и поздний watcher
Quickshell-вотчер может подняться позже user-сервиса трея. Нужен retry +
`NameOwnerChanged` на `org.kde.StatusNotifierWatcher` /
`org.freedesktop.StatusNotifierWatcher`. Источник: `deploy/blood-tray.py`
(исторический python-хелпер; актуальный Blood-трей — `tray/src/main.blood`).

## 2026-12-27 — Реальный микрофон для тестов не использовать
В тишине с шумом сервер может вернуть ассистентскую фразу; для живых замеров —
null sink + `phrase10s.wav` + возврат default source.
