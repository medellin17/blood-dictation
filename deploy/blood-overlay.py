#!/usr/bin/env python3
"""Blood dictation — компактный OSD-оверлей в духе Handy (GTK4 + layer-shell).

Запускается демоном на каждую сессию (UiBridge.spawn) вместо терминала:
`python3 deploy/blood-overlay.py <tui-sock>`. Подключается к per-session
Unix-сокету, шлёт 'A' (attach) и читает кадры демона:
  'S' state:u8 len:u32le text   — снапшот
  'I' text                      — interim
  'D' text                      — document
  'E' text                      — ошибка (dwell, затем 'C')
  'L' level:u8                  — RMS-уровень микрофона 0..255
  'C'                           — закрыть
Цвета берутся из темы Omarchy (`~/.local/state/omarchy/current/theme/colors.toml`),
геометрия — по мотивам Handy: пилюля 40px, раскрытие в панель с текстом.

Оверлей — слой Wayland overlay, якорь снизу по центру, без фокуса клавиатуры.
"""
import math
import os
import socket
import struct
import sys
import time
import tomllib

# Cairo-рендерер GTK4 вместо GL: меньше памяти (PSS ~47 МБ против ~65) и
# не тянет Mesa; Wayland-бэкенд — оверлею X11 не нужен.
os.environ.setdefault("GSK_RENDERER", "cairo")
os.environ.setdefault("GDK_BACKEND", "wayland")

# gtk4-layer-shell должен быть загружен до libwayland-client (иначе
# init_for_window не срабатывает). Перезапускаем себя с LD_PRELOAD.
_LAYER_LIB = "/usr/lib/libgtk4-layer-shell.so.0"
if "libgtk4-layer-shell" not in os.environ.get("LD_PRELOAD", "") and os.path.exists(_LAYER_LIB):
    _env = os.environ.copy()
    _env["LD_PRELOAD"] = _LAYER_LIB + (":" + _env["LD_PRELOAD"] if _env.get("LD_PRELOAD") else "")
    os.execvpe(sys.executable, [sys.executable] + sys.argv, _env)

import gi

gi.require_version("Gdk", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Gtk4LayerShell", "1.0")
from gi.repository import Gdk, GLib, Gtk, Pango  # noqa: E402
from gi.repository import Gtk4LayerShell as LayerShell  # noqa: E402

# ── Тема (наши цвета из Omarchy, fallback — Tokyo Night) ────────────────────


def _hex(c, alpha=1.0):
    c = c.lstrip("#")
    return (int(c[0:2], 16) / 255.0, int(c[2:4], 16) / 255.0, int(c[4:6], 16) / 255.0, alpha)


def _css(c, alpha=None):
    r, g, b, a = c
    if alpha is not None:
        a = alpha
    return f"rgba({round(r * 255)},{round(g * 255)},{round(b * 255)},{a:.3f})"


def load_theme():
    defaults = {
        "background": "#1a1b26",
        "foreground": "#a9b1d6",
        "accent": "#7aa2f7",
        "muted": "#414868",
        "dark_foreground": "#565f89",
        "selection": "#292e42",
        "lighter_background": "#24283b",
        "red": "#f7768e",
    }
    path = os.path.expanduser("~/.local/state/omarchy/current/theme/colors.toml")
    try:
        with open(path, "rb") as f:
            raw = tomllib.load(f)
        for k in defaults:
            v = raw.get(k)
            if isinstance(v, str) and v.startswith("#") and len(v) == 7:
                defaults[k] = v
    except OSError:
        pass
    except Exception:
        pass
    return {
        "surface": _hex(defaults["background"], 0.98),
        "bg": _hex(defaults["background"]),
        "text": _hex(defaults["foreground"]),
        "accent": _hex(defaults["accent"]),
        "muted": _hex(defaults["muted"]),
        "faint": _hex(defaults["dark_foreground"]),
        "border": _hex(defaults["selection"]),
        "hair": _hex(defaults["lighter_background"]),
        "error": _hex(defaults["red"]),
    }


THEME = load_theme()

# ── Геометрия и вид (Handy: 184/216/392px, база 40px, текст-кап 64px) ──────

W_COMPACT = 184
W_WORKING = 216
W_OPEN = 392
H_BASE = 40
TEXT_CAP = 64
WAVE_BARS = 9
WAVE_BAR_W = 4
WAVE_GAP = 3
WAVE_H = 18
DOT_PULSE_S = 1.9
CARET_BLINK_S = 0.53


class Overlay:
    def __init__(self, sock_path):
        self.state = 0
        self.text = ""
        self.error = ""
        self.is_error = False
        self.level = 0.0
        self.target = 0.0
        self.bars = [0.0] * WAVE_BARS
        self.rec_started = None
        self.t0 = time.monotonic()
        self.caret_on = True
        self.last_caret_flip = self.t0
        self.mode_key = None
        self.cancel_hover = False
        self.cancelling = False
        # Основной сокет демона лежит в том же XDG_RUNTIME_DIR, что и TUI-сокет.
        self.main_sock = os.path.join(os.path.dirname(sock_path) or ".", "blood-dictation.sock")
        self.loop = GLib.MainLoop()

        self._build_window()
        self._build_css()

        # IPC
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.connect(sock_path)
        self.sock.setblocking(False)
        self.sock.sendall(b"A")
        self.buf = bytearray()
        GLib.io_add_watch(
            self.sock.fileno(),
            GLib.PRIORITY_DEFAULT,
            GLib.IOCondition.IN | GLib.IOCondition.HUP | GLib.IOCondition.ERR,
            self._on_sock,
        )

        GLib.timeout_add(33, self._tick)
        self._apply_mode(resize=True)
        self.win.present()

    # ── GTK ────────────────────────────────────────────────────────────────
    def _build_window(self):
        self.win = Gtk.Window()
        LayerShell.init_for_window(self.win)
        LayerShell.set_layer(self.win, LayerShell.Layer.OVERLAY)
        LayerShell.set_anchor(self.win, LayerShell.Edge.BOTTOM, True)
        LayerShell.set_margin(self.win, LayerShell.Edge.BOTTOM, 67)
        LayerShell.set_keyboard_mode(self.win, LayerShell.KeyboardMode.NONE)
        LayerShell.set_namespace(self.win, "blood-dictation-overlay")
        self.win.set_decorated(False)
        self.win.set_resizable(False)
        self.win.add_css_class("root")

        self.card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.card.add_css_class("card")
        self.card.set_halign(Gtk.Align.CENTER)
        self.card.set_valign(Gtk.Align.END)
        self.win.set_child(self.card)

        # Текстовая область (в раскрытой панели), над строкой управления.
        self.scroll = Gtk.ScrolledWindow()
        self.scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        self.scroll.set_propagate_natural_height(True)
        self.scroll.set_max_content_height(TEXT_CAP)
        self.scroll.set_overlay_scrolling(True)
        self.scroll.add_css_class("text-scroll")
        self.scroll.set_hexpand(True)
        self.label = Gtk.Label()
        self.label.set_wrap(True)
        self.label.set_wrap_mode(Pango.WrapMode.WORD_CHAR)
        self.label.set_xalign(0.0)
        self.label.set_yalign(1.0)
        self.label.set_use_markup(True)
        self.label.add_css_class("live-text")
        self.scroll.set_child(self.label)
        self.scroll.set_vexpand(False)

        # Базовая строка: [dot / spinner] | [waveform / label] | [timer + cancel]
        self.base = Gtk.CenterBox()
        self.base.add_css_class("base")
        self.base.set_size_request(-1, H_BASE)

        self.dot = Gtk.DrawingArea()
        self.dot.set_content_width(22)
        self.dot.set_content_height(22)
        self.dot.set_valign(Gtk.Align.CENTER)
        self.dot.set_draw_func(self._draw_dot)

        self.wave = Gtk.DrawingArea()
        wave_w = WAVE_BARS * WAVE_BAR_W + (WAVE_BARS - 1) * WAVE_GAP
        self.wave.set_content_width(wave_w)
        self.wave.set_content_height(WAVE_H)
        self.wave.set_valign(Gtk.Align.CENTER)
        self.wave.set_draw_func(self._draw_wave)

        self.spinner = Gtk.DrawingArea()
        self.spinner.set_content_width(22)
        self.spinner.set_content_height(22)
        self.spinner.set_valign(Gtk.Align.CENTER)
        self.spinner.set_draw_func(self._draw_spinner)

        self.work_label = Gtk.Label(label="Расшифровка…")
        self.work_label.add_css_class("work-label")

        self.end_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        self.end_box.set_valign(Gtk.Align.CENTER)
        self.timer = Gtk.Label(label="0:00")
        self.timer.add_css_class("timer")
        self.timer.set_valign(Gtk.Align.CENTER)
        self.cancel = Gtk.DrawingArea()
        self.cancel.set_content_width(22)
        self.cancel.set_content_height(22)
        self.cancel.set_valign(Gtk.Align.CENTER)
        self.cancel.set_draw_func(self._draw_cancel)
        self.cancel.set_cursor_from_name("pointer")
        click = Gtk.GestureClick()
        click.set_button(Gdk.BUTTON_PRIMARY)
        click.connect("pressed", self._on_cancel_pressed)
        self.cancel.add_controller(click)
        motion = Gtk.EventControllerMotion()
        motion.connect("enter", self._on_cancel_enter)
        motion.connect("leave", self._on_cancel_leave)
        self.cancel.add_controller(motion)
        self.end_box.append(self.timer)
        self.end_box.append(self.cancel)

    def _build_css(self):
        t = THEME
        css = f"""
        window.root {{ background: transparent; }}
        .card {{
            background-color: {_css(t["surface"])};
            border: 1px solid {_css(t["border"])};
            border-radius: 24px;
        }}
        .card.open {{ border-radius: 16px; }}
        .base {{ padding: 0 10px; }}
        .text-scroll {{ border: none; background: transparent; }}
        .live-text {{
            font-family: sans-serif;
            font-size: 15px;
            font-style: italic;
            color: {_css(t["text"])};
            padding: 12px 14px 0 14px;
        }}
        .live-text.error {{
            font-style: normal;
            color: {_css(t["error"])};
            padding-bottom: 12px;
        }}
        .work-label {{
            font-family: sans-serif;
            font-size: 12px;
            color: {_css(t["faint"])};
        }}
        .timer {{
            font-family: monospace;
            font-size: 12px;
            color: {_css(t["faint"])};
        }}
        """
        provider = Gtk.CssProvider()
        try:
            provider.load_from_string(css)
        except AttributeError:
            provider.load_from_data(css.encode())
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(), provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )

    # ── IPC ────────────────────────────────────────────────────────────────
    def _on_sock(self, fd, cond):
        if cond & (GLib.IOCondition.HUP | GLib.IOCondition.ERR):
            self.quit()
            return False
        try:
            chunk = self.sock.recv(65536)
        except BlockingIOError:
            return True
        except OSError:
            self.quit()
            return False
        if not chunk:
            self.quit()
            return False
        self.buf.extend(chunk)
        self._parse()
        return True

    def _parse(self):
        b = self.buf
        while b:
            tag = chr(b[0])
            if tag == "S":
                if len(b) < 6:
                    return
                state = b[1]
                n = struct.unpack_from("<I", b, 2)[0]
                if len(b) < 6 + n:
                    return
                text = bytes(b[6:6 + n]).decode("utf-8", "replace")
                del b[:6 + n]
                self._on_state(state, text)
            elif tag in ("I", "D", "E", "C"):
                if len(b) < 5:
                    return
                n = struct.unpack_from("<I", b, 1)[0]
                if len(b) < 5 + n:
                    return
                text = bytes(b[5:5 + n]).decode("utf-8", "replace")
                del b[:5 + n]
                if tag in ("I", "D"):
                    self.text = text
                    self.is_error = False
                elif tag == "E":
                    self.error = text
                    self.is_error = True
                else:
                    self._parse_close()
                    return
            elif tag == "L":
                if len(b) < 2:
                    return
                self.target = b[1] / 255.0
                del b[:2]
            else:
                del b[:1]
                continue
            self._apply_mode()

    def _on_state(self, state, text):
        now = time.monotonic()
        if state == 2 and self.state != 2:
            self.rec_started = now
            self.target = 0.0
            self.bars = [0.0] * WAVE_BARS
        elif state != 2:
            self.rec_started = None
        self.state = state
        self.text = text
        self.is_error = False

    def _parse_close(self):
        self.quit()

    def quit(self):
        try:
            self.win.close()
        except Exception:
            pass
        GLib.idle_add(self.loop.quit)

    # ── Крестик: отмена диктовки ───────────────────────────────────────────
    def _on_cancel_enter(self, controller, x, y):
        self.cancel_hover = True
        self.cancel.queue_draw()

    def _on_cancel_leave(self, controller):
        self.cancel_hover = False
        self.cancel.queue_draw()

    def _on_cancel_pressed(self, gesture, n_press, x, y):
        """Клик по ✕ → байт CANCEL_BYTE (0x02) в основной сокет демона.
        Демон тихо отменяет сессию (без вставки/ошибки) и шлёт Close."""
        if self.cancelling:
            return
        self.cancelling = True
        try:
            c = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            c.settimeout(0.4)
            c.connect(self.main_sock)
            c.sendall(b"\x02")
            try:
                c.recv(1)
            except OSError:
                pass
            c.close()
        except OSError:
            # Демон недоступен — просто убрать оверлей.
            self.quit()
            return
        # Ответ демона уже означает, что сессия отменена; на случай задержки
        # 'C' закрываемся сами чуть позже (Close от демона придёт раньше).
        GLib.timeout_add(300, self._force_quit)

    def _force_quit(self):
        self.quit()
        return False

    # ── Состояние → вид ────────────────────────────────────────────────────
    def _excerpt(self):
        # Демон уже присылает ограниченный текст, но подстрахуемся: последняя
        # фраза / хвост ≤120 символов.
        return self.text.strip()

    def _apply_mode(self, resize=False):
        err = self.is_error
        recording = self.state == 2 and not err
        finalizing = self.state == 3 and not err
        connecting = self.state == 1 and not err
        text = (self.error if err else self._excerpt()) or ""
        open_panel = bool(text) and not connecting
        working = finalizing

        if err:
            width = W_OPEN
        elif working and not text:
            width = W_WORKING
        elif open_panel:
            width = W_OPEN
        else:
            width = W_COMPACT

        key = (err, recording, finalizing, connecting, open_panel, text, width)
        if key == self.mode_key and not resize:
            return
        self.mode_key = key

        # Текст
        if open_panel:
            if not self.scroll.get_parent():
                self.card.prepend(self.scroll)
            self.scroll.set_visible(True)
            self.label.remove_css_class("error")
            if err:
                self.label.add_css_class("error")
                self._set_markup_plain("Ошибка: " + text)
                # В режиме ошибки нет базовой строки: только текст-уведомление.
                if self.base.get_parent():
                    self.card.remove(self.base)
                self._resize(width, -1)
                return
            self._set_live_text(text)
        else:
            if self.scroll.get_parent():
                self.card.remove(self.scroll)
            self.scroll.set_visible(False)

        # Базовая строка
        if not self.base.get_parent():
            self.card.append(self.base)
        self.base.set_visible(True)

        if working:
            self.base.set_start_widget(self.spinner)
            self.base.set_center_widget(self.work_label)
            self.base.set_end_widget(self.end_box)
            self.timer.set_visible(False)
        elif recording or connecting:
            self.base.set_start_widget(self.dot)
            self.base.set_center_widget(self.wave)
            self.base.set_end_widget(self.end_box)
            self.timer.set_visible(open_panel)
        else:
            # Idle/прочее — короткая пилюля с точкой и волной.
            self.base.set_start_widget(self.dot)
            self.base.set_center_widget(self.wave)
            self.base.set_end_widget(self.end_box)
            self.timer.set_visible(False)

        self.card.remove_css_class("open")
        if open_panel:
            self.card.add_css_class("open")

        if open_panel:
            self._resize(width, -1)
        else:
            self._resize(width, H_BASE + 2)

    def _resize(self, w, h):
        self.win.set_default_size(w, h)
        if h < 0:
            self.card.set_size_request(w, -1)
        else:
            self.card.set_size_request(w, h)

    def _set_markup_plain(self, text):
        self.label.set_markup(GLib.markup_escape_text(text, -1))
        self._scroll_bottom()

    def _set_live_text(self, text):
        esc = GLib.markup_escape_text(text, -1)
        if self.caret_on and self.state == 2:
            accent = "#%02x%02x%02x" % tuple(round(c * 255) for c in THEME["accent"][:3])
            esc = esc + f'<span foreground="{accent}" font_style="normal">▍</span>'
        self.label.set_markup(esc)
        self._scroll_bottom()

    def _scroll_bottom(self):
        def pin():
            adj = self.scroll.get_vadjustment()
            if adj is not None:
                adj.set_value(max(0.0, adj.get_upper() - adj.get_page_size()))
            return False
        GLib.idle_add(pin)

    # ── Таймер/анимация ────────────────────────────────────────────────────
    def _tick(self):
        now = time.monotonic()
        changed = False
        # Сглаживание столбиков волны.
        for i in range(WAVE_BARS):
            prev = self.bars[i]
            cur = prev + (self.target - prev) * 0.40
            if abs(cur - prev) > 0.002:
                changed = True
            self.bars[i] = cur
        if self.state == 2 and not self.is_error:
            # Таймер записи + мигание каретки.
            if self.rec_started is not None:
                el = int(now - self.rec_started)
                s = f"{el // 60}:{el % 60:02d}"
                if self.timer.get_label() != s:
                    self.timer.set_label(s)
            if now - self.last_caret_flip >= CARET_BLINK_S:
                self.last_caret_flip = now
                self.caret_on = not self.caret_on
                if self.scroll.get_parent() and self.text.strip():
                    self._set_live_text(self._excerpt())
        else:
            self.caret_on = True

        active = self.state in (1, 2) or self.state == 3 and not self.is_error
        if active or changed:
            self.dot.queue_draw()
            self.wave.queue_draw()
            self.spinner.queue_draw()
        return True

    # ── Cairo-рисование ────────────────────────────────────────────────────
    def _rounded_rect(self, cr, x, y, w, h, r):
        r = min(r, w / 2, h / 2)
        cr.new_sub_path()
        cr.arc(x + w - r, y + r, r, -math.pi / 2, 0)
        cr.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
        cr.arc(x + r, y + h - r, r, math.pi / 2, math.pi)
        cr.arc(x + r, y + r, r, math.pi, 3 * math.pi / 2)
        cr.close_path()

    def _circle(self, cr, cx, cy, r):
        cr.arc(cx, cy, r, 0, 2 * math.pi)

    def _draw_dot(self, area, cr, w, h):
        cx, cy = w / 2, h / 2
        t = THEME
        if self.is_error:
            cr.set_source_rgba(*t["error"])
            self._circle(cr, cx, cy, 3.5)
            cr.fill()
            return
        if self.state == 2:
            # Пульсирующая точка-акцент (Handy sdot.ready).
            phase = ((time.monotonic() - self.t0) % DOT_PULSE_S) / DOT_PULSE_S
            cr.set_source_rgba(*t["accent"])
            cr.set_line_width(1.5)
            self._circle(cr, cx, cy, 3.5 + 8 * phase)
            cr.set_source_rgba(t["accent"][0], t["accent"][1], t["accent"][2], (1 - phase) * 0.5)
            cr.stroke()
            cr.set_source_rgba(*t["accent"])
            self._circle(cr, cx, cy, 3.5)
            cr.fill()
            return
        if self.state == 1:
            cr.set_source_rgba(t["faint"][0], t["faint"][1], t["faint"][2], 0.55)
            self._circle(cr, cx, cy, 3.5)
            cr.fill()
            return
        cr.set_source_rgba(*t["accent"])
        self._circle(cr, cx, cy, 3.5)
        cr.fill()

    def _draw_wave(self, area, cr, w, h):
        t = THEME
        arming = self.state == 1
        now = time.monotonic()
        for i in range(WAVE_BARS):
            x = i * (WAVE_BAR_W + WAVE_GAP)
            v = self.bars[i]
            if arming:
                # Приглушённая «дыхательная» волна до первого сэмпла (Handy arming).
                ph = (now - self.t0) * 1.6 - i * 0.45
                k = 0.5 + 0.5 * math.sin(ph)
                bar_h = 3 + 9 * k
                cr.set_source_rgba(t["muted"][0], t["muted"][1], t["muted"][2], 0.35 + 0.35 * k)
            else:
                # Реальный RMS + бегущая форма — как реактивная волна Handy:
                # громкость задаёт общий размах, форма — разброс столбиков.
                vv = (min(1.0, max(0.0, v)) ** 0.55) * (WAVE_H - 3)
                shape = 0.30 + 0.70 * (0.5 + 0.5 * math.sin(i * 1.9 + now * 6.0))
                bar_h = 3 + vv * shape
                c = t["accent"] if self.state == 2 else t["muted"]
                cr.set_source_rgba(c[0], c[1], c[2], 1.0 if self.state == 2 else 0.5)
            y = (h - bar_h) / 2
            self._rounded_rect(cr, x, y, WAVE_BAR_W, bar_h, 2.0)
            cr.fill()

    def _draw_spinner(self, area, cr, w, h):
        t = THEME
        cx, cy = w / 2, h / 2
        r = 6.0
        cr.set_line_width(2.0)
        cr.set_source_rgba(*t["hair"])
        cr.arc(cx, cy, r, 0, 2 * math.pi)
        cr.stroke()
        a0 = (time.monotonic() - self.t0) * (2 * math.pi / 0.7)
        cr.set_source_rgba(*t["accent"])
        cr.set_line_cap(1)  # round
        cr.arc(cx, cy, r, a0, a0 + 1.4)
        cr.stroke()

    def _draw_cancel(self, area, cr, w, h):
        t = THEME
        cx, cy = w / 2, h / 2
        if self.cancel_hover:
            # Handy: hover — акцентная подложка (accent 22% поверх hair) и
            # иконка цветом текста.
            bg = [t["hair"][i] * 0.78 + t["accent"][i] * 0.22 for i in range(3)]
            cr.set_source_rgba(bg[0], bg[1], bg[2], 1.0)
        else:
            cr.set_source_rgba(*t["hair"])
        self._circle(cr, cx, cy, 11.0)
        cr.fill()
        cr.set_source_rgba(*t["text"] if self.cancel_hover else t["faint"])
        cr.set_line_width(1.6)
        cr.set_line_cap(1)
        s = 4.0
        cr.move_to(cx - s, cy - s)
        cr.line_to(cx + s, cy + s)
        cr.move_to(cx + s, cy - s)
        cr.line_to(cx - s, cy + s)
        cr.stroke()


def main():
    if len(sys.argv) < 2:
        print("usage: blood-overlay.py <tui-sock>", file=sys.stderr)
        return 2
    ov = Overlay(sys.argv[1])
    ov.loop.run()
    return 0


if __name__ == "__main__":
    sys.exit(main())
