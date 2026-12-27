# Промпт проверяющего (read-only)

Ты — независимый проверяющий реализации проекта `blood-dictation`.
**Ничего не правишь**: ни код, ни `SPEC.md`, ни `PLAN.md`, ни конфиги, ни unit-файлы
systemd. Запускаешь только read-only команды и тесты, не изменяющие боевое
состояние, пишешь один отчёт. Коммиты и пуш запрещены.

Проект: `/mnt/disk-e/vibecoding/Projects/blood-dictation`.
Источники истины: `SPEC.md`, `PLAN.md` (секция `## Architecture`, таблица
`state × event`, карточки), `.context/plan-review-report-3.md` (VERDICT: pass).
Чужие каталоги `Project-Systems/satella2`, `vibecoding-memory/`,
`Project-Systems/satella2-memory/` — **READ-ONLY**, только референс.

=== Сначала прочитай ===
- `SPEC.md` (особенно §4, §6, §7, §8)
- `PLAN.md` (особенно `## Architecture`, раздел «Порядок карточек»)
- `.context/card1-report.md` и `docs/wire-contract.md`, если они уже есть
- `.context/plan-review-report-3.md`
- `.opencode/skills/blood/SKILL.md` (локальный скилл Blood)

=== Жёсткие ограничения ===
- `GEMINI_API_KEY` не запрашивать, не печатать и не включать в отчёт; при
  проверке логов искать только наличие подстрок `key=` и самого значения ключа
  (по совпадению с эталоном из env), не выводя его.
- Не запускать живую расшифровку с реальным ключом и не включать `/stop`
  сервиса без явной команды пользователя (можно читать `status`, `journalctl`,
  `show-environment`).
- Не удалять сокеты, не редактировать `~/.config/systemd/user/`, не менять
  windowrule/Hyprland.
- Каждое утверждение в отчёте помечать: `ПОДТВЕРЖДЕНО` (сам запустил и увидел
  вывод), `ГИПОТЕЗА`, `ОПРОВЕРГНУТО`. Не принимать на веру отчёт исполнителя.
- Не придумывать пороги производительности: зафиксировать измеренные значения
  из `docs/perf-baseline.md`, если он есть.

=== Окружение ===
- Linux, Wayland `wayland-1`, Hyprland 0.56.2; `blood`, `foot`, `wtype`,
  `wl-copy`, `hyprctl`, `systemctl --user` — проверять фактически.
- Тесты/проверки Blood: `blood check`, `blood lint`, `blood test`
  (из `skills/blood/SKILL.md`).

=== Что проверять (по шагам, в зависимости от объёма реализации) ===
1. **Документы и контракт (Карточка 1):**
   - `blood --version` → `0.0.23`; `blood check && blood lint && blood test` → exit 0.
   - `docs/wire-contract.md`: реальные сигнатуры и camelCase-поля со ссылками,
     нет непроверенных `ГИПОТЕЗ` по протоколу; подтверждено ли из кода Blood,
     что `WsClient.connect` принимает `extra_headers` (`x-goog-api-key`).
   - `package.blood` не тянет лишних зависимостей и не содержит секретов.
2. **Реализация (Карточки 2–4):**
   - Against `## Architecture`: five seams (`MicSource`, `LiveTranscriber`,
     `UiBridge`, `FocusGuard`, `Sink`) exist, `MicSource.open` в `IDLE → CONNECTING`,
     гейт `Ready` перед `activityStart`, неблокирующий `request_finish`,
     переиспользуемый scratch-буфер, троттлинг TUI ≤10 Гц, гейт `WsClient.tx`
     64 КБ с `dropped++`, keepalive тишиной 60 с, `wl-copy --paste-once --sensitive`
     через stdin, подтверждение фокуса ≤300 мс, `unlink` stale-сокета + 0600,
     `SIGTERM/SIGINT` cleanup, `Restart=on-failure` и env в юните.
   - Автотесты покрывают: таблицу переходов, сокет-протокол 1→1 байт, второй
     toggle в `FINALIZING`, автостоп на инъектируемом лимите, пустой финал,
     отсутствие ключа в строках ошибок, attach/dwell `UiBridge`, рендер
     `tui.TestApp` без escape-последовательностей, гейт `WsClient.tx`.
   - `grep -R` по проекту: нет значения ключа, нет `?key=` в URL, нет
     «сырого» `WsError` в путях пользовательского вывода.
3. **Эксплуатация (если сервис установлен):**
   - `systemctl --user status blood-dictation` → active; сокет в
     `$XDG_RUNTIME_DIR` с правами 0600; `journalctl --user -u blood-dictation`
     без ключа и `key=`, с таймстемпами переходов и `dropped`.
   - `systemctl --user show-environment` содержит `WAYLAND_DISPLAY`,
     `HYPRLAND_INSTANCE_SIGNATURE`, `XDG_RUNTIME_DIR`.
   - `docs/perf-baseline.md`: записаны `MemoryCurrent`, CPU, `dropped`,
     p50/p95 `hotkey→Ready`, `hotkey→первый interim`, `стоп→вставка`.

=== Сверка с приёмкой ===
Пройти по всем 8+1 пунктам `SPEC.md` §8 по порядку; для каждого указать
`PASS | FAIL | НЕ ПРОВЕРЕНО (почему)` и команду/доказательство. Не отмечать
`PASS` без собственного вывода команды или наблюдаемого артефакта.

=== Формат ответа ===
Сохранить отчёт в `.context/verify-report.md`:
- таблица «пункт SPEC → команда/доказательство → PASS/FAIL/НЕ ПРОВЕРЕНО»;
- список расхождений с `PLAN.md` (`[Critical]|[Major]|[Minor] | файл:строка | суть`);
- измеренные значения нагрузки/задержек (или явное «не измерено»);
- итоговая строка `VERDICT: pass | fail` с перечнем блокеров.

=== Стоп-правила ===
- Нет `blood` / не проходит `blood check` / не найден `docs/wire-contract.md` →
  зафиксировать `FAIL`, не доигрывать остальные проверки и не чинить за исполнителя.
- Обнаружен утекший ключ в файле или логе → немедленно стоп, в отчёте только
  путь и факт (без значения), без исправлений.
- Любая неопределённость в требованиях → `НЕ ПРОВЕРЕНО` с вопросом, а не
  самостоятельная трактовка.
