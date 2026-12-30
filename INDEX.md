---
confidence: high
status: active
last_verified: 2026-12-27
---

# Blood dictation — Index

Навигация по документации проекта. Вход агента — [AGENTS.md](AGENTS.md).

| Документ | Назначение | Когда читать |
|---|---|---|
| [AGENTS.md](AGENTS.md) | Вход: стек, команды, правила, ссылки | В начале любой сессии |
| [README.md](README.md) | Что это, установка, использование | Человеку / новый пользователь |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Компоненты, seam'ы, поток данных, владельцы состояния | Перед правкой архитектуры/поведения |
| [OPERATIONS.md](OPERATIONS.md) | Запуск, systemd, логи, диагностика, микрофон-риг | Деплой и разбор инцидентов |
| [SYSTEM_INVARIANTS.md](SYSTEM_INVARIANTS.md) | Проверяемые табу (ключ, ALSA, буфер, фильтры) | Перед правкой кода, в ревью |
| [CHANGELOG.md](CHANGELOG.md) | Что менялось по датам | История изменений |
| [docs/wire-contract.md](docs/wire-contract.md) | Raw-WS контракт Gemini Live, факты с источниками | Протокол, поля, live-smoke |
| [docs/perf-baseline.md](docs/perf-baseline.md) | Перф-замеры до/после оптимизации | Любая оптимизация скорости |
| [docs/perf-plan.md](docs/perf-plan.md) | План оптимизации скорости и статус | Продолжение работ по скорости |
| [docs/handoff.md](docs/handoff.md) | Бриф для чистой сессии/субагента | Передача задачи |
| [PACKAGING.md](PACKAGING.md) | Arch-пакет, совместимость с дистрибутивами, процедура релиза | Упаковка и релиз |
| [docs/adr/0001-alsa-and-raw-ws.md](docs/adr/0001-alsa-and-raw-ws.md) | Решение: ALSA FFI + raw WebSocket вместо Python-стека | Почему так устроено |
| [knowledge/bugs.md](knowledge/bugs.md) | Симптом → корень → фикс (реальные баги) | Диагностика похожих симптомов |
| [knowledge/patterns.md](knowledge/patterns.md) | Грабли и обходы (Blood, Hyprland, Wayland) | Правки в этих зонах |
| [SPEC.md](SPEC.md), [PLAN.md](PLAN.md) | Рабочие артефакты задачи (не редактировать без команды) | Требования и карточки |
| [tray/](tray/) | Трей на Blood (SNI + dbusmenu, свой D-Bus wire-кодек) | Трей, сборка `blood_tray` |
| [docs/plan-native-osd.md](docs/plan-native-osd.md) | План и ревью нативного OSD вместо Python/GTK4 fallback | Реализация OSD |
| [deploy/](deploy/) | systemd-юниты, OSD-плагин Omarchy shell (`deploy/omarchy-plugin/blood-dictation/`), нативный fallback `deploy/native-osd/`, hyprland-бинды | Деплой |
