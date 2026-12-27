#!/usr/bin/env python3
"""Blood dictation — иконка в трее (StatusNotifierItem поверх D-Bus).

У Blood нет D-Bus в stdlib, поэтому трей — небольшой helper на python-dbus.
Запускается как отдельный systemd user service (blood-dictation-tray.service)
рядом с демоном. Omarchy-шелл хостит StatusNotifierItem'ы через
Quickshell.Services.SystemTray (виджет omarchy.tray), поэтому иконка появляется
в трее. Контекстное меню: «Выйти из приложения» →
`systemctl --user stop blood-dictation blood-dictation-tray` (останавливает
демон и этот service; иконка исчезает).

Ключ и расшифровка сюда не попадают — helper только регистрирует иконку и
дёргает systemctl.

Сигнатуры com.canonical.dbusmenu — по спеке libdbusmenu/Quickshell
(src/dbus/dbusmenu/com.canonical.dbusmenu.xml в репозитории quickshell):
GetLayout(ii,as)→(u,(ia{sv}av)), GetGroupProperties(ai,as)→a(ia{sv}),
GetProperty(i,s)→v, Event(i,s,v,u), AboutToShow(i)→b.
"""

import subprocess
import sys

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
_bus = dbus.SessionBus()

SNI_BUS = "org.blood.Dictation"
ITEM_PATH = dbus.ObjectPath("/org/blood/Dictation")
MENU_PATH = dbus.ObjectPath("/org/blood/Dictation/Menu")

ICON_NAME = "audio-input-microphone"
TITLE = "Blood dictation"
QUIT_LABEL = "Выйти из приложения"

# Свойства org.kde.StatusNotifierItem (типизированы под D-Bus).
_SNI_PROPS = {
    "Category": dbus.String("Application"),
    "Id": dbus.String("blood-dictation"),
    "Title": dbus.String(TITLE),
    "Status": dbus.String("Active"),
    "IconName": dbus.String(ICON_NAME),
    "Menu": dbus.ObjectPath(MENU_PATH),
    "ItemIsMenu": dbus.Boolean(False),
}

# Свойства com.canonical.dbusmenu (спека: Version u, TextDirection s,
# Status s, IconThemePath as).
_MENU_PROPS = {
    "Version": dbus.Int32(1),
    "TextDirection": dbus.String("ltr"),
    "Status": dbus.String("active"),
    "IconThemePath": dbus.Array([], signature="s"),
}


def quit_app() -> None:
    """«Выйти из приложения»: остановить демон и tray-service."""
    try:
        subprocess.run(
            ["systemctl", "--user", "stop", "blood-dictation", "blood-dictation-tray"],
            check=False,
            timeout=10,
        )
    except Exception as exc:  # noqa: BLE001 — helper не должен падать ради тред-стопа
        print(f"blood-tray: stop failed: {exc}", file=sys.stderr)


def _item(item_id: int, props: dict, children: list) -> dbus.Struct:
    """Узел dbusmenu-разкладки (ia{sv}av): id, свойства, дети-варианты.

    python-dbus:dbus.Variant нет; элементы массива с signature="v"
    оборачиваются в variant автоматически, значения a{sv} — тоже.
    """
    child_arr = dbus.Array([_item(*c) for c in children], signature="v")
    return dbus.Struct((dbus.Int32(item_id), props, child_arr), signature="(ia{sv}av)")


class Menu(dbus.service.Object):
    """com.canonical.dbusmenu с единственным пунктом «Выйти из приложения»."""

    def __init__(self, bus, path):
        super().__init__(bus, path)

    @dbus.service.method("com.canonical.dbusmenu", in_signature="ii" + "as", out_signature="u(ia{sv}av)")
    def GetLayout(self, parentId, recursionDepth, propertyNames):
        root = _item(0, {}, [(1, {"label": QUIT_LABEL}, [])])
        return dbus.Int32(1), root

    @dbus.service.method("com.canonical.dbusmenu", in_signature="ai" + "as", out_signature="a(ia{sv})")
    def GetGroupProperties(self, ids, propertyNames):
        out = dbus.Array(signature="(ia{sv})")
        for i in ids:
            out.append(dbus.Struct((dbus.Int32(i), {"label": dbus.String(QUIT_LABEL)}), signature="(ia{sv})"))
        return out

    @dbus.service.method("com.canonical.dbusmenu", in_signature="is", out_signature="v")
    def GetProperty(self, item_id, name):
        if name == "label" and int(item_id) == 1:
            return dbus.String(QUIT_LABEL)
        return dbus.String("")

    @dbus.service.method("com.canonical.dbusmenu", in_signature="isvu", out_signature="")
    def Event(self, item_id, event_id, data, timestamp):
        if event_id == "clicked" and int(item_id) == 1:
            quit_app()

    @dbus.service.method("com.canonical.dbusmenu", in_signature="i", out_signature="b")
    def AboutToShow(self, item_id):
        return dbus.Boolean(True)

    # Стандартный интерфейс свойств для объекта меню.
    @dbus.service.method(dbus.PROPERTIES_IFACE, in_signature="ss", out_signature="v")
    def Get(self, iface, prop):
        return _MENU_PROPS.get(prop, dbus.String(""))

    @dbus.service.method(dbus.PROPERTIES_IFACE, in_signature="s", out_signature="a{sv}")
    def GetAll(self, iface):
        return dict(_MENU_PROPS)

    @dbus.service.signal("com.canonical.dbusmenu", signature="a(ia{sv})a(ias)")
    def ItemsPropertiesUpdated(self, updated_props, removed_props):
        pass

    @dbus.service.signal("com.canonical.dbusmenu", signature="ui")
    def LayoutUpdated(self, revision, parent):
        pass


class StatusNotifierItem(dbus.service.Object):
    """org.kde.StatusNotifierItem: иконка + меню + активация = выход."""

    def __init__(self, bus, path):
        super().__init__(bus, path)

    @dbus.service.method("org.kde.StatusNotifierItem", in_signature="ii", out_signature="")
    def Activate(self, x, y):
        quit_app()

    @dbus.service.method("org.kde.StatusNotifierItem", in_signature="iii", out_signature="")
    def SecondaryActivate(self, x, y, button):
        quit_app()

    @dbus.service.method("org.kde.StatusNotifierItem", in_signature="ii", out_signature="")
    def Scroll(self, delta, orientation):
        pass

    @dbus.service.method(dbus.PROPERTIES_IFACE, in_signature="ss", out_signature="v")
    def Get(self, iface, prop):
        return _SNI_PROPS.get(prop, dbus.String(""))

    @dbus.service.method(dbus.PROPERTIES_IFACE, in_signature="s", out_signature="a{sv}")
    def GetAll(self, iface):
        return dict(_SNI_PROPS)

    @dbus.service.signal("org.kde.StatusNotifierItem", signature="")
    def TransferComplete(self):
        pass


def register_with_watcher(bus) -> bool:
    """Зарегистрировать SNI у StatusNotifierWatcher (org.kde / org.freedesktop).

    У Quickshell вотчер: RegisterStatusNotifierItem(in s service) — ОДИН
    аргумент, полный адрес «service/path» либо только service (тогда вотчер
    сам добавит «/StatusNotifierItem»; см. qualifiedItem в
    src/services/status_notifier/watcher.cpp).
    """
    address = SNI_BUS + str(ITEM_PATH)
    for watcher_name in (
        "org.kde.StatusNotifierWatcher",
        "org.freedesktop.StatusNotifierWatcher",
    ):
        try:
            watcher = bus.get_object(watcher_name, "/StatusNotifierWatcher")
            watcher.RegisterStatusNotifierItem(
                address, dbus_interface="org.kde.StatusNotifierWatcher"
            )
            return True
        except dbus.exceptions.DBusException:
            continue
    return False


def main() -> int:
    bus = _bus
    # Имя владельца SNI.
    bus_name = dbus.service.BusName(SNI_BUS, bus)
    item = StatusNotifierItem(bus, ITEM_PATH)
    menu = Menu(bus, MENU_PATH)

    # Вотчер (Quickshell/waybar) может подняться позже нашего сервиса —
    # тогда регистрация в main() падала молча и иконки не было вовсе.
    # Поэтому: (1) периодический retry, пока не зарегистрируемся;
    # (2) повторная регистрация, если вотчер перезапустился (NameOwnerChanged).
    state = {"registered": False, "warned": False}

    def try_register(reason: str = "") -> bool:
        if register_with_watcher(bus):
            if not state["registered"]:
                print(f"blood-tray: registered with StatusNotifierWatcher ({reason or 'startup'})")
            state["registered"] = True
            return True
        state["registered"] = False
        if not state["warned"]:
            print("blood-tray: StatusNotifierWatcher не найден — ждём появления (retry)", file=sys.stderr)
            state["warned"] = True
        return False

    def retry_register() -> bool:
        if state["registered"]:
            return False  # таймер больше не нужен
        return not try_register("retry")

    def on_name_owner_changed(name, old_owner, new_owner):
        if name in ("org.kde.StatusNotifierWatcher", "org.freedesktop.StatusNotifierWatcher"):
            if new_owner:
                def _register_once():
                    try_register("watcher appeared")
                    return False  # one-shot idle source

                GLib.idle_add(_register_once)
            else:
                state["registered"] = False

    bus.add_signal_receiver(
        on_name_owner_changed,
        signal_name="NameOwnerChanged",
        dbus_interface="org.freedesktop.DBus",
    )
    if not try_register("startup"):
        GLib.timeout_add_seconds(2, retry_register)

    loop = GLib.MainLoop()
    try:
        loop.run()
    except KeyboardInterrupt:
        pass
    finally:
        del item
        del menu
        bus_name.dispose()
    return 0


if __name__ == "__main__":
    sys.exit(main())