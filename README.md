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
  процесса); fallback — нативный `deploy/native-osd/blood-overlay` (C99 +
  Wayland layer-shell v4, ~52 КБ, PSS ~2–7 МБ).
- Вставка в исходное окно (`wl-copy` → возврат фокуса Hyprland → `Ctrl+V`),
  текст остаётся в буфере обмена; без целевого окна — копируется только в буфер.
- Иконка в трее (`StatusNotifierItem`, отдельный бинарник `blood_tray` на Blood, ~2.5 МиБ RSS, без Python) с пунктом «Выйти из приложения».
- Защита от тишины: ответы-отказы ассистента и эмодзи/знаки без букв
  не вставляются.

## Установка на Arch (пакет)

Пакет подходит для **любого Arch-производного дистрибутива с Hyprland**
(Endeavour, CachyOS, Manjaro, Garuda и др.) — Omarchy не обязателен:

```bash
mkdir -p /tmp/blood-pkg && cp PKGBUILD /tmp/blood-pkg/ && cd /tmp/blood-pkg && makepkg -si
cp /usr/share/blood-dictation/blood-dictation.env.example ~/.config/systemd/user/blood-dictation.env
chmod 600 ~/.config/systemd/user/blood-dictation.env   # вписать GEMINI_API_KEY
systemctl --user daemon-reload && systemctl --user enable --now blood-dictation blood-dictation-tray
```

Хоткей `CTRL+SPACE` → `/usr/bin/blood_dictation --toggle` (пример —
`deploy/hyprland-bind.conf`). Без Omarchy shell OSD работает через GTK4
layer-shell fallback; трей — через любой `StatusNotifierItem`-хост (например,
waybar с модулем tray). Поддержка других Wayland-композиторов (Sway, Niri,
GNOME) требует отдельного слоя `FocusGuard` вместо `hyprctl`.

## Установка из исходников (кратко)

1. Собрать: `export PATH="$HOME/.blood/bin:$PATH"; make -C deploy/native-osd`,
   `blood build --release --opt z --lto full -o blood_dictation` и трей
   `(cd tray && blood build --release --opt z --lto full -o ../blood_tray)`.
2. Скопировать `deploy/blood-dictation.service` и `deploy/blood-dictation-tray.service`
   в `~/.config/systemd/user/`, создать
   `~/.config/systemd/user/blood-dictation.env` (0600) с `GEMINI_API_KEY=...`.
3. `systemctl --user daemon-reload && systemctl --user enable --now blood-dictation blood-dictation-tray`.
4. В `~/.config/hypr/bindings.lua` — `CTRL+SPACE` на `<path>/blood_dictation --toggle`.
5. OSD: слинковать `deploy/omarchy-plugin/blood-dictation` в
   `~/.config/omarchy/plugins/medellin17.blood-dictation` и добавить
   `{"id":"medellin17.blood-dictation"}` в `~/.config/omarchy/shell.json` →
   `"plugins"` (hot-reload). Без плагина демон сам откатывается на
   `deploy/native-osd/blood-overlay` (нативный layer-shell), правило Hyprland не нужно.

Подробности, диагностика и тестовый микрофон-риг — [OPERATIONS.md](OPERATIONS.md).

## Проверки

```bash
make -C deploy/native-osd check
blood check && blood lint && blood test && blood build --release --opt z --lto full -o blood_dictation
```

Ожидаемо: `osd-test: all passed`, `check` ok, `lint` exit 0 (7 accepted advice), `test` 71/71 passed.

## Документация

Карта — [INDEX.md](INDEX.md). Архитектура — [ARCHITECTURE.md](ARCHITECTURE.md),
правила и команды — [AGENTS.md](AGENTS.md).

## Лицензия

MIT — см. [LICENSE](LICENSE).
