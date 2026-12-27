# Blood dictation

Голосовая диктовка для Hyprland/Omarchy: нажал `CTRL+SPACE`, говоришь,
нажал ещё раз — текст вставляется в активное окно и остаётся в буфере обмена.
Работает на [Blood](https://github.com/anomalyco/blood) `v0.0.25`:
нативный демон с ALSA-захватом и raw WebSocket к
`gemini-transcribe-live-1` (`BidiGenerateContent`).

## Что умеет

- Резидентный демон (`systemd --user`), в IDLE не жжёт CPU и почти не ест RAM.
- OSD-оверлей в стиле Handy (внизу по центру): скруглённая карточка-пилюля,
  пульсирующая точка, реактивная волна из уровня микрофона, таймер,
  кликабельный ✕ (отмена без вставки), только текущая фраза курсивом; цвета —
  из темы Omarchy. Живой OSD — резидентный плагин Omarchy shell
  (`deploy/omarchy-plugin/blood-dictation`, Quickshell, без отдельного
  процесса); fallback — `deploy/blood-overlay.py` (GTK4 + layer-shell).
- Вставка в исходное окно (`wl-copy` → возврат фокуса Hyprland → `Ctrl+V`),
  текст остаётся в буфере обмена; без целевого окна — копируется только в буфер.
- Иконка в трее (`StatusNotifierItem`, отдельный бинарник `blood_tray` на Blood, ~2.5 МиБ RSS, без Python) с пунктом «Выйти из приложения».
- Защита от тишины: ответы-отказы ассистента и эмодзи/знаки без букв
  не вставляются.

## Установка (кратко)

1. Собрать: `export PATH="$HOME/.blood/bin:$PATH"; blood build -o blood_dictation`
   и трей `(cd tray && blood build -o ../blood_tray)`.
2. Скопировать `deploy/blood-dictation.service` и `deploy/blood-dictation-tray.service`
   в `~/.config/systemd/user/`, создать
   `~/.config/systemd/user/blood-dictation.env` (0600) с `GEMINI_API_KEY=...`.
3. `systemctl --user daemon-reload && systemctl --user enable --now blood-dictation blood-dictation-tray`.
4. В `~/.config/hypr/bindings.lua` — `CTRL+SPACE` на `<path>/blood_dictation --toggle`.
5. OSD: слинковать `deploy/omarchy-plugin/blood-dictation` в
   `~/.config/omarchy/plugins/medellin17.blood-dictation` и добавить
   `{"id":"medellin17.blood-dictation"}` в `~/.config/omarchy/shell.json` →
   `"plugins"` (hot-reload). Без плагина демон сам откатывается на
   `deploy/blood-overlay.py` (GTK4 + layer-shell), правило Hyprland не нужно.

Подробности, диагностика и тестовый микрофон-риг — [OPERATIONS.md](OPERATIONS.md).

## Проверки

```bash
blood check && blood lint && blood test && blood build -o blood_dictation
```

Ожидаемо: `check` ok, `lint` exit 0 (7 accepted advice), `test` 58/58 passed.

## Документация

Карта — [INDEX.md](INDEX.md). Архитектура — [ARCHITECTURE.md](ARCHITECTURE.md),
правила и команды — [AGENTS.md](AGENTS.md).

## Лицензия

MIT — см. [LICENSE](LICENSE).
