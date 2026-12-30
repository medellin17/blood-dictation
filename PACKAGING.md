# Упаковка и релиз (Arch Linux)

## Совместимость

- `blood_dictation` и `blood_tray` — нативные Linux x86_64 ELF, зависят только
  от `libasound.so.2` и glibc (проверено `ldd`). Blood нужен только для сборки.
- Работает на **любом Arch + Hyprland** (Omarchy не обязателен):
  `FocusGuard.Hyprland` использует `hyprctl activewindow -j` и
  `hyprctl eval hl.dispatch(hl.dsp.focus(...))` (Hyprland 0.56 Lua);
  вставка — `wl-copy`/`wtype`; захват — ALSA `default`.
- OSD: резидентный плагин Omarchy shell (`Service.qml`) либо нативный
  layer-shell fallback (`deploy/native-osd/blood-overlay`, C99, ~52 КБ,
  PSS ~2–7 МБ вместо ~47 МБ у прежнего Python/GTK4), не привязан к Omarchy.
- Трей: `StatusNotifierItem` через D-Bus — любой SNI-хост (Omarchy tray, waybar).
- Другие Wayland-композиторы и X11 **не поддерживаются без отдельного слоя
  `FocusGuard`** под конкретный композитор.

## Расположение в пакете

Бинарники ставятся в `/usr/lib/blood-dictation/` вместе с
`deploy/native-osd/blood-overlay` (путь ищется относительно `argv[0]` демона,
см. `overlay_bin_path`), в `/usr/bin/` — симлинки для `--toggle`/`--cancel`.
Рантайм-зависимости OSD: `wayland`, `cairo`, `freetype2`, `ttf-liberation`.
Юниты в `/usr/lib/systemd/user/` пропатчены под этот путь; `EnvironmentFile`
допускает отсутствие файла, пока пользователь не вписал `GEMINI_API_KEY`.

## Сборка пакета

```bash
mkdir -p /tmp/blood-pkg && cp PKGBUILD /tmp/blood-pkg/
cd /tmp/blood-pkg && makepkg -si
```

`PKGBUILD` пинит тулчейн Blood `0.0.25` (как `package.blood`), проверяет его
SHA-256 по официальному `SHA256SUMS.txt` и собирает оба бинарника из
исходников архива с зафиксированным `_commit` флагами
`--release --opt z --lto full` (плотная сборка: 1.24 МБ / 1.19 МБ сжатия
вместо 2.19 МБ, PSS демона 4.13 МБ вместо 4.96 МБ). `makepkg` запускается из отдельного каталога: по умолчанию он берёт `./src`
как `srcdir` и затирал бы исходники проекта при запуске из корня репозитория.

## Новый релиз

1. Обновить `pkgver` в `PKGBUILD` и прогнать
   `make -C deploy/native-osd && make -C deploy/native-osd check` и
   `blood check && blood lint && blood test && blood build --release --opt z --lto full -o blood_dictation`.
2. Закоммитить и запушить `master`, зафиксировать полный SHA коммита в
   `PKGBUILD` (`_commit`) и записать sha256 архива
   `https://github.com/medellin17/blood-dictation/archive/<sha>.tar.gz`
   в `sha256sums[0]`, снова запушить.
3. `git tag -a v<pkgver> -m "v<pkgver>" && git push origin v<pkgver>`.
4. `gh release create v<pkgver> --title "v<pkgver>" --generate-notes PKGBUILD`
   (исходники GitHub приложит автоматически).
