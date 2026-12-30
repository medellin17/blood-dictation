# Maintainer: medellin17
pkgname=blood-dictation
pkgver=0.2.0
pkgrel=1
pkgdesc='Voice dictation for Hyprland via Gemini Live (native Blood daemon)'
arch=('x86_64')
url='https://github.com/medellin17/blood-dictation'
license=('MIT')
depends=(
  'alsa-lib'
  'cairo'
  'freetype2'
  'hyprland'
  'systemd'
  'ttf-liberation'
  'wayland'
  'wl-clipboard'
  'wtype'
)
makedepends=('base-devel' 'wayland')
optdepends=(
  'quickshell: resident OSD panel on Omarchy shell (otherwise native layer-shell OSD is used)'
  'pipewire-alsa: ALSA default capture device under PipeWire'
  'pulseaudio-alsa: ALSA default capture device under PulseAudio'
)
# Собирать пакет из отдельного каталога (не из корня репозитория), иначе
# makepkg использует ./src как srcdir и затирает исходники проекта:
#   mkdir -p /tmp/blood-pkg && cp PKGBUILD /tmp/blood-pkg/ && cd /tmp/blood-pkg && makepkg -si

# Пин тулчейна Blood из package.blood; бинарники собираются из исходников,
# для запуска Blood не нужен.
_blood_ver=0.0.25
_commit=5df438be0860f9dc387d94f33a46c8aef5b93dbe
source=(
  "$pkgname-$pkgver.tar.gz::https://github.com/medellin17/blood-dictation/archive/$_commit.tar.gz"
  "blood-$_blood_ver-linux-x86_64.tar.gz::https://github.com/anomalyco/blood/releases/download/v$_blood_ver/blood-$_blood_ver-linux-x86_64.tar.gz"
)
sha256sums=(
  '434abf5f5101e5e707d43063b4e42926adf7e2b7198c8893e80a575da12b548b'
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
  make -C deploy/native-osd
  make -C deploy/native-osd check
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

  # Бинарники и нативный OSD лежат рядом: uibridge ищет
  # <dir>/deploy/native-osd/blood-overlay относительно argv[0] демона.
  install -Dm755 "$_src/blood_dictation" "$pkgdir$_libdir/blood_dictation"
  install -Dm755 "$_src/blood_tray" "$pkgdir$_libdir/blood_tray"
  install -Dm755 "$_src/deploy/native-osd/blood-overlay" \
    "$pkgdir$_libdir/deploy/native-osd/blood-overlay"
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

OSD: без Omarchy shell работает нативный layer-shell OSD (~2–7 МиБ PSS). Трей — любой
StatusNotifierItem-хост (например, waybar с модулем tray).
Требуется Hyprland (Captured/focus через hyprctl) и Wayland; ALSA default
обычно обеспечивается pipewire-alsa или pulseaudio-alsa.
EOF
}
