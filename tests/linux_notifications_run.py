#!/usr/bin/env python3
"""A notification server on the session bus for imlui_tests, whose LinuxNotifications tests show to it: run twice, with
a server that shows the text as it is and with one that reads markup in it.

    dbus-run-session -- python3 linux_notifications_run.py <imlui_tests>
"""
import os
import subprocess
import sys
import threading

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

NAME = "org.freedesktop.Notifications"
got = []
capabilities = ["body"]


class Server(dbus.service.Object):
    @dbus.service.method(NAME, out_signature="ssss")
    def GetServerInformation(self):
        return "test", "imlui", "1", "1.2"

    @dbus.service.method(NAME, out_signature="as")
    def GetCapabilities(self):
        return capabilities

    @dbus.service.method(NAME, in_signature="susssasa{sv}i", out_signature="u")
    def Notify(self, app, replaces, icon, title, text, actions, hints, expire):
        got.append((str(app), str(title), str(text)))
        return len(got)


dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
name = dbus.service.BusName(NAME, bus, do_not_queue=True)
server = Server(bus, "/org/freedesktop/Notifications")
loop = GLib.MainLoop()
result = []


def run():
    environment = {**os.environ, "IMLUI_TEST_NOTIFICATION_SERVER": "1"}
    for more in [], ["body-markup"]:
        capabilities.extend(more)
        result.append(subprocess.run([sys.argv[1], "--gtest_filter=LinuxNotifications.*"], env=environment).returncode)
    GLib.idle_add(loop.quit)


threading.Thread(target=run).start()
loop.run()
app = "imlui.test.notifications"
expected = [
    ("imlui � test", "caf�", "é and �"),
    (app, "<b>", "a < b && <b>c</b>"),
    ("imlui � test", "caf�", "é and �"),
    (app, "<b>", "a &lt; b &amp;&amp; &lt;b&gt;c&lt;/b&gt;"),
]
if got != expected:
    print(f"the server got {got!a}, not {expected!a}")
sys.exit(any(result) or got != expected)
