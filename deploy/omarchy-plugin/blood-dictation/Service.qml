import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland
import Quickshell.Wayland
import qs.Commons
import qs.Commons as Commons
import qs.Ui

// Resident OSD for Blood voice dictation.
//
// Listens on $XDG_RUNTIME_DIR/blood-dictation-osd.sock. The daemon connects
// per session and sends one hex-encoded binary frame per line (newline is the
// delimiter; the binary protocol is shared with the legacy TUI):
//   'S' state:u8 len:u32le text   — snapshot
//   'I' text                      — interim
//   'D' text                      — document
//   'E' text                      — error (shown until close)
//   'L' level:u8                  — RMS microphone level 0..255
//   'C'                           — close
// Keeping the overlay in the long-lived Omarchy shell removes the per-session
// Python + GTK4 process (~47 MiB peak).
Item {
  id: root

  property bool open: false
  property int state: 0
  property string text: ""
  property string errorText: ""
  property bool isError: false
  property real target: 0
  property var bars: [0, 0, 0, 0, 0, 0, 0, 0, 0]
  property real recStarted: 0
  property int elapsed: 0
  property real nowMs: Date.now()
  property real t0: Date.now()
  property bool caretOn: true
  property real lastCaretFlip: Date.now()
  property bool cancelHover: false
  property bool cancelling: false
  property var targetScreen: null

  readonly property bool openPanel: root.isError || (root.text.trim().length > 0 && root.state !== 1)
  readonly property bool working: root.state === 3 && !root.isError
  readonly property bool recording: root.state === 2 && !root.isError
  readonly property bool connecting: root.state === 1 && !root.isError

  readonly property int compactW: 184
  readonly property int workingW: 216
  readonly property int openW: 392
  readonly property int cardWidth: root.isError
    ? root.openW
    : (root.working && !root.openPanel ? root.workingW : (root.openPanel ? root.openW : root.compactW))
  readonly property int textHeight: root.openPanel
    ? Math.max(28, Math.min(liveText.implicitHeight, 64)) + (root.isError ? 24 : 10)
    : 0
  readonly property int cardHeight: root.isError ? root.textHeight : root.textHeight + 40

  readonly property color colAccent: Commons.Color.accent
  readonly property color colMuted: Commons.Color.muted
  readonly property color colText: Commons.Color.foreground
  readonly property color colUrgent: Commons.Color.urgent
  readonly property color colHair: Util.alpha(Commons.Color.foreground, 0.12)
  readonly property string timerText: Math.floor(root.elapsed / 60) + ":" + ("0" + (root.elapsed % 60)).slice(-2)
  // Хвост длинного транскрипта: OSD показывает последние ~110 символов
  // (последнюю фразу), а не начало — текст не «застывает» на лимите строк.
  function tailText() {
    var t = root.text.trim()
    var limit = 110
    if (t.length > limit) {
      t = t.slice(t.length - limit)
      var cut = t.indexOf(" ")
      if (cut > 0 && cut < 18) t = t.slice(cut + 1)
    }
    return t
  }

  function focusedScreen() {
    var monitor = Hyprland.focusedMonitor
    var name = monitor ? String(monitor.name || "") : ""
    for (var i = 0; i < Quickshell.screens.length; i++) {
      if (Quickshell.screens[i].name === name) return Quickshell.screens[i]
    }
    return Quickshell.screens.length > 0 ? Quickshell.screens[0] : null
  }

  function hide() {
    root.open = false
    root.cancelling = false
  }

  onOpenChanged: {
    if (root.open && !root.targetScreen) root.targetScreen = root.focusedScreen()
  }

  Connections {
    target: Quickshell
    function onScreensChanged() {
      if (root.open) root.targetScreen = root.focusedScreen()
    }
  }

  function resetSession() {
    root.target = 0
    root.elapsed = 0
    root.recStarted = 0
    root.bars = [0, 0, 0, 0, 0, 0, 0, 0, 0]
    root.caretOn = true
  }

  function onState(st, txt) {
    if (st === 2 && root.state !== 2) {
      root.recStarted = Date.now()
      root.target = 0
      root.elapsed = 0
      root.bars = [0, 0, 0, 0, 0, 0, 0, 0, 0]
    } else if (st !== 2) {
      root.recStarted = 0
    }
    root.state = st
    root.text = txt
    root.errorText = ""
    root.isError = false
    root.open = true
    root.t0 = Date.now()
    root.lastCaretFlip = root.t0
    root.caretOn = true
  }

  function utf8Decode(bytes) {
    var out = ""
    var i = 0
    while (i < bytes.length) {
      var c = bytes[i++] & 0xff
      if (c < 0x80) {
        out += String.fromCharCode(c)
      } else if (c < 0xe0 && i < bytes.length) {
        var c2 = bytes[i++] & 0xff
        out += String.fromCharCode(((c & 0x1f) << 6) | (c2 & 0x3f))
      } else if (c < 0xf0 && i + 1 < bytes.length) {
        var c3 = bytes[i++] & 0xff
        var c4 = bytes[i++] & 0xff
        out += String.fromCharCode(((c & 0x0f) << 12) | ((c3 & 0x3f) << 6) | (c4 & 0x3f))
      } else if (i + 2 < bytes.length) {
        var d2 = bytes[i++] & 0xff
        var d3 = bytes[i++] & 0xff
        var d4 = bytes[i++] & 0xff
        var cp = (((c & 0x07) << 18) | ((d2 & 0x3f) << 12) | ((d3 & 0x3f) << 6) | (d4 & 0x3f)) - 0x10000
        out += String.fromCharCode(0xd800 + (cp >> 10), 0xdc00 + (cp & 0x3ff))
      }
    }
    return out
  }

  function parseFrames(bytes, sock) {
    var j = 0
    while (j < bytes.length) {
      var tag = bytes[j] & 0xff
      if (tag === 83) { // 'S'
        if (bytes.length < j + 6) return
        var st = bytes[j + 1] & 0xff
        var n = (bytes[j + 2] | (bytes[j + 3] << 8) | (bytes[j + 4] << 16) | (bytes[j + 5] << 24)) >>> 0
        if (bytes.length < j + 6 + n) return
        var txt = root.utf8Decode(bytes.slice(j + 6, j + 6 + n))
        j += 6 + n
        root.onState(st, txt)
      } else if (tag === 73 || tag === 68 || tag === 69 || tag === 67) {
        if (bytes.length < j + 5) return
        var n2 = (bytes[j + 1] | (bytes[j + 2] << 8) | (bytes[j + 3] << 16) | (bytes[j + 4] << 24)) >>> 0
        if (bytes.length < j + 5 + n2) return
        var txt2 = root.utf8Decode(bytes.slice(j + 5, j + 5 + n2))
        j += 5 + n2
        if (tag === 73 || tag === 68) { // 'I' / 'D'
          root.text = txt2
          root.isError = false
          root.open = true
        } else if (tag === 69) { // 'E'
          root.errorText = txt2
          root.isError = true
          root.open = true
        } else { // 'C'
          root.hide()
          if (sock) sock.connected = false
          return
        }
      } else if (tag === 76) { // 'L'
        if (bytes.length < j + 2) return
        root.target = (bytes[j + 1] & 0xff) / 255.0
        j += 2
      } else {
        j += 1
      }
    }
  }

  function onLine(line, sock) {
    var s = String(line).trim()
    if (s.length < 2 || (s.length % 2) !== 0) return
    var bytes = []
    for (var i = 0; i < s.length; i += 2) {
      var v = parseInt(s.substr(i, 2), 16)
      if (isNaN(v)) return
      bytes.push(v)
    }
    root.parseFrames(bytes, sock)
  }

  function tick() {
    var now = Date.now()
    root.nowMs = now
    var tgt = root.target
    for (var i = 0; i < root.bars.length; i++) {
      root.bars[i] = root.bars[i] + (tgt - root.bars[i]) * 0.40
    }
    if (root.state === 2 && root.recStarted > 0) {
      root.elapsed = Math.floor((now - root.recStarted) / 1000)
    }
    if (root.recording && now - root.lastCaretFlip >= 530) {
      root.lastCaretFlip = now
      root.caretOn = !root.caretOn
    } else if (!root.recording) {
      root.caretOn = true
    }
    dotCanvas.requestPaint()
    waveCanvas.requestPaint()
    spinCanvas.requestPaint()
  }

  function cancel() {
    if (root.cancelling) return
    root.cancelling = true
    cancelSock.path = Quickshell.env("XDG_RUNTIME_DIR") + "/blood-dictation.sock"
    cancelSock.connected = true
    cancelFallback.restart()
  }

  Timer {
    id: animTimer
    interval: 33
    repeat: true
    running: root.open && (root.state === 1 || root.state === 2 || root.working)
    onTriggered: root.tick()
  }

  Timer {
    id: cancelFallback
    interval: 600
    onTriggered: {
      cancelSock.connected = false
      root.hide()
    }
  }

  Socket {
    id: cancelSock
    onConnectionStateChanged: {
      if (connected) {
        write("\u0002")
        flush()
      }
    }
  }

  // IPC: resident daemon -> plugin over a fixed runtime socket.
  SocketServer {
    active: true
    path: Quickshell.env("XDG_RUNTIME_DIR") + "/blood-dictation-osd.sock"
    handler: Socket {
      id: conn
      parser: SplitParser {
        splitMarker: "\n"
        onRead: function(data) {
          root.onLine(String(data), conn)
        }
      }
      onConnectionStateChanged: {
        if (!connected && root.open && !root.cancelling) root.hide()
      }
    }
  }

  // Small layer-shell surface sized to the card (a fullscreen overlay would
  // allocate a ~15 MiB 2560x1440 buffer inside the shell for one pill).
  PanelWindow {
    id: panel
    visible: root.open && !!root.targetScreen
    screen: root.targetScreen
    color: "transparent"
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "blood-dictation-overlay"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    anchors { bottom: true; left: true }
    margins {
      bottom: Style.space(67)
      left: root.targetScreen ? Math.max(0, Math.round((root.targetScreen.width - root.cardWidth) / 2)) : 0
    }
    implicitWidth: root.cardWidth
    implicitHeight: root.cardHeight
    mask: Region {
      item: root.open ? card : null
    }
    onVisibleChanged: {
      if (visible) root.targetScreen = root.focusedScreen()
    }

    Rectangle {
      id: card
      x: 0
      y: 0
      width: root.cardWidth
      height: root.cardHeight
      radius: root.openPanel ? 16 : 24
      color: Util.alpha(Commons.Color.background, 0.97)
      border.width: 1
      border.color: Commons.Color.popups.border
      clip: true

      // Text panel (interim / document / error): последний хвост фразы,
      // чтобы растущий транскрипт всегда показывал свежие слова.
      Text {
        id: liveText
        visible: root.openPanel
        x: 14
        y: root.isError ? 12 : 10
        width: root.cardWidth - 28
        textFormat: Text.PlainText
        text: root.isError
          ? ("Ошибка: " + root.errorText)
          : (root.tailText() + (root.recording && root.caretOn ? "▍" : ""))
        font.family: Style.font.family
        font.pixelSize: root.isError ? Style.font.title : Math.round(Style.font.body * 1.25)
        font.italic: !root.isError
        color: root.isError ? root.colUrgent : root.colText
        wrapMode: Text.Wrap
      }

      // Base row: dot/spinner | wave or working label | timer + cancel.
      Item {
        id: baseRow
        visible: !root.isError
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 40

        Canvas {
          id: dotCanvas
          visible: !root.working
          x: 10
          y: 9
          width: 22
          height: 22
          onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var cx = width / 2, cy = height / 2
            if (root.recording) {
              var phase = ((root.nowMs - root.t0) % 1900) / 1900
              ctx.strokeStyle = String(root.colAccent)
              ctx.lineWidth = 1.5
              ctx.globalAlpha = (1 - phase) * 0.5
              ctx.beginPath()
              ctx.arc(cx, cy, 3.5 + 8 * phase, 0, 2 * Math.PI)
              ctx.stroke()
              ctx.globalAlpha = 1
              ctx.fillStyle = String(root.colAccent)
              ctx.beginPath()
              ctx.arc(cx, cy, 3.5, 0, 2 * Math.PI)
              ctx.fill()
            } else if (root.connecting) {
              ctx.fillStyle = String(root.colMuted)
              ctx.globalAlpha = 0.55
              ctx.beginPath()
              ctx.arc(cx, cy, 3.5, 0, 2 * Math.PI)
              ctx.fill()
            } else {
              ctx.fillStyle = String(root.colAccent)
              ctx.beginPath()
              ctx.arc(cx, cy, 3.5, 0, 2 * Math.PI)
              ctx.fill()
            }
          }
        }

        Canvas {
          id: spinCanvas
          visible: root.working
          x: 10
          y: 9
          width: 22
          height: 22
          onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var cx = width / 2, cy = height / 2
            ctx.lineWidth = 2
            ctx.strokeStyle = String(root.colHair)
            ctx.beginPath()
            ctx.arc(cx, cy, 6, 0, 2 * Math.PI)
            ctx.stroke()
            var a0 = ((root.nowMs - root.t0) / 1000) * (2 * Math.PI / 0.7)
            ctx.strokeStyle = String(root.colAccent)
            ctx.lineCap = "round"
            ctx.beginPath()
            ctx.arc(cx, cy, 6, a0, a0 + 1.4)
            ctx.stroke()
          }
        }

        Item {
          id: centerArea
          anchors.left: dotCanvas.right
          anchors.right: endBox.left
          anchors.top: parent.top
          anchors.bottom: parent.bottom

          Canvas {
            id: waveCanvas
            visible: !root.working
            anchors.centerIn: parent
            width: 60
            height: 18
            onPaint: {
              var ctx = getContext("2d")
              ctx.reset()
              var arming = root.connecting
              var now = root.nowMs / 1000
              var t0 = root.t0 / 1000
              for (var i = 0; i < 9; i++) {
                var x = i * 7
                var v = root.bars[i]
                var barH
                if (arming) {
                  var ph = (now - t0) * 1.6 - i * 0.45
                  var k = 0.5 + 0.5 * Math.sin(ph)
                  barH = 3 + 9 * k
                  ctx.globalAlpha = 0.35 + 0.35 * k
                  ctx.fillStyle = String(root.colMuted)
                } else {
                  var vv = Math.pow(Math.min(1, Math.max(0, v)), 0.55) * (18 - 3)
                  var shape = 0.30 + 0.70 * (0.5 + 0.5 * Math.sin(i * 1.9 + now * 6.0))
                  barH = 3 + vv * shape
                  ctx.globalAlpha = root.recording ? 1.0 : 0.5
                  ctx.fillStyle = String(root.recording ? root.colAccent : root.colMuted)
                }
                var y = (18 - barH) / 2
                var r = 2
                var x2 = x + 4
                var y2 = y + barH
                ctx.beginPath()
                ctx.moveTo(x + r, y)
                ctx.arcTo(x2, y, x2, y2, r)
                ctx.arcTo(x2, y2, x, y2, r)
                ctx.arcTo(x, y2, x, y, r)
                ctx.arcTo(x, y, x2, y, r)
                ctx.closePath()
                ctx.fill()
              }
              ctx.globalAlpha = 1
            }
          }

          Text {
            visible: root.working
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: "Расшифровка…"
            font.family: Style.font.family
            font.pixelSize: Style.font.body
            color: root.colMuted
          }
        }

        Row {
          id: endBox
          anchors.right: parent.right
          anchors.rightMargin: 10
          anchors.verticalCenter: parent.verticalCenter
          spacing: 10

          Text {
            visible: root.recording && root.openPanel
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: root.timerText
            font.family: Style.font.family
            font.pixelSize: Style.font.body
            color: root.colMuted
          }

          Item {
            width: 22
            height: 22
            anchors.verticalCenter: parent.verticalCenter

            Canvas {
              id: cancelCanvas
              anchors.fill: parent
              onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                var cx = width / 2, cy = height / 2
                ctx.fillStyle = String(root.cancelHover ? Util.alpha(root.colAccent, 0.28) : root.colHair)
                ctx.beginPath()
                ctx.arc(cx, cy, 11, 0, 2 * Math.PI)
                ctx.fill()
                ctx.strokeStyle = String(root.cancelHover ? root.colText : root.colMuted)
                ctx.lineWidth = 1.6
                ctx.lineCap = "round"
                ctx.beginPath()
                ctx.moveTo(cx - 4, cy - 4)
                ctx.lineTo(cx + 4, cy + 4)
                ctx.moveTo(cx + 4, cy - 4)
                ctx.lineTo(cx - 4, cy + 4)
                ctx.stroke()
              }
            }

            MouseArea {
              anchors.fill: parent
              hoverEnabled: true
              cursorShape: Qt.PointingHandCursor
              onEntered: {
                root.cancelHover = true
                cancelCanvas.requestPaint()
              }
              onExited: {
                root.cancelHover = false
                cancelCanvas.requestPaint()
              }
              onClicked: root.cancel()
            }
          }
        }
      }
    }
  }
}
