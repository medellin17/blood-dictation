# Blood dictation

Голосовая диктовка для Hyprland/Omarchy: нажал `CTRL+SPACE`, говоришь,
нажал ещё раз — текст вставляется в активное окно и остаётся в буфере обмена.
Работает на [Blood](https://github.com/anomalyco/blood) `v0.0.23`:
нативный демон с ALSA-захватом и raw WebSocket к
`gemini-transcribe-live-1` (`BidiGenerateContent`).

## Что умеет

- Резидентный демон (`systemd --user`), в IDLE не жжёт CPU и почти не ест RAM.
- Мини-OSD (`foot`, `no_focus` внизу экрана): состояние и предпросмотр текста.
- Вставка в исходное окно (`wl-copy` → возврат фокуса Hyprland → `Ctrl+V`),
  текст остаётся в буфере обмена; без целевого окна — копируется только в буфер.
- Иконка в трее (`StatusNotifierItem`) с пунктом «Выйти из приложения».
- Защита от тишины: ответы-отказы ассистента и эмодзи/знаки без букв
  не вставляются.

## Установка (кратко)

1. Собрать: `export PATH="$HOME/.blood/bin:$PATH"; blood build -o blood_dictation`.
2. Скопировать `deploy/blood-dictation.service` и `deploy/blood-dictation-tray.service`
   в `~/.config/systemd/user/`, создать
   `~/.config/systemd/user/blood-dictation.env` (0600) с `GEMINI_API_KEY=...`.
3. `systemctl --user daemon-reload && systemctl --user enable --now blood-dictation blood-dictation-tray`.
4. В `~/.config/hypr/bindings.lua` — `CTRL+SPACE` на `<path>/blood_dictation --toggle`,
   в `hyprland.lua` — правило окна `blood-dictation-tui` (`no_focus`, OSD).

Подробности, диагностика и тестовый микрофон-риг — [OPERATIONS.md](OPERATIONS.md).

## Проверки

```bash
blood check && blood lint && blood test && blood build -o blood_dictation
```

Ожидаемо: `check` ok, `lint` exit 0 (7 accepted advice), `test` 52/52 passed.

## Документация

Карта — [INDEX.md](INDEX.md). Архитектура — [ARCHITECTURE.md](ARCHITECTURE.md),
правила и команды — [AGENTS.md](AGENTS.md).
