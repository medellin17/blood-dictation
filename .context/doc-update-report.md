# Documentation Update Report

- Дата: 2026-12-27
- Проект: `/mnt/disk-e/vibecoding/Projects/blood-dictation`
- Профиль входа: standard, `AGENTS.md`
- Изменённые файлы кода: `src/main.blood`, `src/daemon.blood`, `src/live.blood`,
  `src/uibridge.blood`, `src/ui.blood`, `src/deliver.blood`, `src/focus.blood`,
  тесты; `deploy/blood-tray.py`.
- Затронуто документов: 14 (создано 9, обновлено 5).

## Что создано
- `INDEX.md` — карта документации проекта.
- `README.md` — что умеет, установка, использование.
- `ARCHITECTURE.md` — компоненты/seam'ы, поток, владельцы состояния,
  ограничения и точки пересмотра.
- `OPERATIONS.md` — сборка, systemd, хоткей/OSD, диагностика, null-sink риг,
  безопасность.
- `SYSTEM_INVARIANTS.md` — 8 проверяемых табу.
- `docs/adr/0001-alsa-and-raw-ws.md` — выбор ALSA FFI + raw WS.
- `knowledge/bugs.md`, `knowledge/patterns.md` — реальные баги и грабли сессии.
- `CHANGELOG.md` — изменения 2026-12-27.

## Что обновлено
- `AGENTS.md` — ссылки на проектный `INDEX.md` и доки, текущий фокус.
- `docs/handoff.md` — актуальный контекст (52/52, скорость, доки).
- `docs/wire-contract.md` — §9.7 (оптимизация, фильтры, reap, трей, 1011).
- `docs/perf-baseline.md` — §5 замеры после оптимизации.
- `docs/perf-plan.md` — статус выполнения P0–P1.
- Вне проекта: `Projects/INDEX.md` — строка `blood-dictation`.

## Architecture/ADR delta
- `ARCHITECTURE.md` создан; решение ALSA+raw WS зафиксировано в
  `docs/adr/0001-alsa-and-raw-ws.md`. `SPEC.md`/`PLAN.md` не тронуты.

## Что намеренно не тронуто
- `SPEC.md`, `PLAN.md` — рабочие артефакты задачи, правка только по команде.
- `.context/card1..4-report.md` — исторические отчёты, не переписываются.

## Новые записи knowledge
- `knowledge/bugs.md` — 10 записей (все по фактам сессии/кода).
- `knowledge/patterns.md` — 8 записей.

## Аудит (`doc-auditor`)
- Выполнена ручная проверка по чеклисту layout-contract: вход один
  (`AGENTS.md`), `INDEX.md` — единая навигация, ссылки живые, заглушек нет,
  факты не продублированы в `SYSTEM_INVARIANTS.md`. Отдельный отчёт
  `doc-auditor` не запускался (нет отдельного запроса на аудит).
