# Maintainer: medellin17
pkgname=blood-dictation
pkgver=0.1.1
pkgrel=1
pkgdesc='Voice dictation for Hyprland via Gemini Live (native Blood daemon)'
arch=('x86_64')
url='https://github.com/medellin17/blood-dictation'
license=('MIT')
depends=(
  'alsa-lib'
  'gtk4'
  'gtk4-layer-shell'
  'hyprland'
  'python-gobject'
  'systemd'
  'wl-clipboard'
  'wtype'
)
optdepends=(
  'quickshell: resident OSD panel on Omarchy shell (otherwise GTK4 fallback is used)'
  'pipewire-alsa: ALSA default capture device under PipeWire'
  'pulseaudio-alsa: ALSA default capture device under PulseAudio'
)
# makepkg по умолчанию берёт ./src как srcdir, что затирает исходники проекта
# в ./src при сборке прямо из репозитория — выносим во временные каталоги.
srcdir="$startdir/.makepkg-src"
pkgdir="$startdir/.makepkg-pkg"

# Пин тулчейна Blood из package.blood; бинарники собираются из исходников,
# для запуска Blood не нужен.
_blood_ver=0.0.25
_commit=0961fb68df02672e84c2f8ee5a2dcd8d5b9baaba
source=(
  "$pkgname-$pkgver.tar.gz::https://github.com/medellin17/blood-dictation/archive/$_commit.tar.gz"
  "blood-$_blood_ver-linux-x86_64.tar.gz::https://github.com/anomalyco/blood/releases/download/v$_blood_ver/blood-$_blood_ver-linux-x86_64.tar.gz"
)
sha256sums=(
  'd3e505d84b3bd900d291cddfc436eb1726aa49b6a818ca9043ee1aa280094c56'
  '0c5e90877eda2a174500dbe02f37b35b0c5e771a7e60919b3eb42cb517fd7e84'
)

prepare() {
  # Распаковать тулчейн Blood в отдельный каталог: std-store должен лежать
  # рядом с бинарником blood (автопоиск по расположению исполняемого файла).
  mkdir -p "$srcdir/blood-toolchain"
  tar -xzf "$srcdir/blood-$_blood_ver-linux-x86_64.tar.gz" -C "$srcdir/blood-toolchain"
}

build() {
  export PATH="$srcdir/blood-toolchain:$PATH"
  cd "$srcdir/blood-dictation-$_commit"
  blood check
  blood lint >/dev/null
  blood test
  # Плотная сборка: −43% размера и −17% PSS относительно default-сборки.
  blood build --release --opt z --lto full -o blood_dictation
  (cd tray && blood build --release --opt z --lto full -o ../blood_tray)
}

package() {
  local _src="$srcdir/blood-dictation-$_commit"
  local _libdir="/usr/lib/blood-dictation"

  # Бинарники и GTK4-fallback OSD лежат рядом: uibridge ищет
  # <dir>/deploy/blood-overlay.py относительно argv[0] демона.
  install -Dm755 "$_src/blood_dictation" "$pkgdir$_libdir/blood_dictation"
  install -Dm755 "$_src/blood_tray" "$pkgdir$_libdir/blood_tray"
  install -Dm644 "$_src/deploy/blood-overlay.py" "$pkgdir$_libdir/deploy/blood-overlay.py"
  mkdir -p "$pkgdir/usr/bin"
  ln -s "../lib/blood-dictation/blood_dictation" "$pkgdir/usr/bin/blood_dictation"
  ln -s "../lib/blood-dictation/blood_tray" "$pkgdir/usr/bin/blood_tray"

  # Systemd user-юниты: пути под пакет, отсутствие env-файла не роняет юнит
  # (демон покажет OSD-ошибку «GEMINI_API_KEY не задан»).
  install -Dm644 "$_src/deploy/blood-dictation.service" "$pkgdir/usr/lib/systemd/user/blood-dictation.service"
  install -Dm644 "$_src/deploy/blood-dictation-tray.service" "$pkgdir/usr/lib/systemd/user/blood-dictation-tray.service"
  sed -i \
    -e "s|^ExecStart=.*blood_dictation daemon|ExecStart=$_libdir/blood_dictation daemon|" \
    -e 's|^EnvironmentFile=%h/|EnvironmentFile=-%h/|' \
    "$pkgdir/usr/lib/systemd/user/blood-dictation.service"
  sed -i \
    -e "s|^ExecStart=.*blood_tray|ExecStart=$_libdir/blood_tray|" \
    "$pkgdir/usr/lib/systemd/user/blood-dictation-tray.service"

  install -Dm644 "$_src/deploy/blood-dictation.env.example" "$pkgdir/usr/share/blood-dictation/blood-dictation.env.example"
  install -Dm644 "$_src/deploy/hyprland-bind.conf" "$pkgdir/usr/share/blood-dictation/hyprland-bind.conf"
  install -Dm644 "$_src/LICENSE" "$pkgdir/usr/share/licenses/$pkgname/LICENSE"

  # Опциональный резидентный OSD-плагин для Omarchy shell.
  install -Dm644 "$_src/deploy/omarchy-plugin/blood-dictation/Service.qml" \
    "$pkgdir/usr/share/blood-dictation/omarchy-plugin/Service.qml"
  install -Dm644 "$_src/deploy/omarchy-plugin/blood-dictation/manifest.json" \
    "$pkgdir/usr/share/blood-dictation/omarchy-plugin/manifest.json"

  install -Dm644 /dev/stdin "$pkgdir/usr/share/applications/blood-dictation.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Blood Dictation
Comment=Голосовой диктант (CTRL+SPACE)
Exec=systemctl --user start blood-dictation blood-dictation-tray
Icon=audio-input-microphone
Terminal=false
StartupNotify=false
Categories=AudioVideo;Audio;
EOF
}

post_install() {
  cat <<'EOF'

Blood dictation установлен. Для запуска:
  1. cp /usr/share/blood-dictation/blood-dictation.env.example ~/.config/systemd/user/blood-dictation.env
     chmod 600 ~/.config/systemd/user/blood-dictation.env
     и вписать GEMINI_API_KEY=... (Google AI Studio)
  2. systemctl --user daemon-reload
     systemctl --user enable --now blood-dictation blood-dictation-tray
  3. В конфиге Hyprland повесить CTRL+SPACE на:
     /usr/bin/blood_dictation --toggle
     (готовый пример: /usr/share/blood-dictation/hyprland-bind.conf)

OSD: без Omarchy shell работает GTK4 layer-shell fallback. Трей — любой
StatusNotifierItem-хост (например, waybar с модулем tray).
Требуется Hyprland (Captured/focus через hyprctl) и Wayland; ALSA default
обычно обеспечивается pipewire-alsa или pulseaudio-alsa.
EOF
}
