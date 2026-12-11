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

    # A notification titled "slow" is answered after 2 s (LinuxNotifications.ShowDoesntWaitForTheServer).
    @dbus.service.method(NAME, in_signature="susssasa{sv}i", out_signature="u", async_callbacks=("reply", "error"))
    def Notify(self, app, replaces, icon, title, text, actions, hints, expire, reply, error):
        got.append((str(app), str(title), str(text)))
        n = len(got)
        if title == "slow":
            GLib.timeout_add(2000, lambda: reply(dbus.UInt32(n)) and False)
        else:
            reply(dbus.UInt32(n))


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
later = [(app, "slow", ""), (app, "before", ""), (app, "after", "")]
expected = [
    ("imlui � test", "caf�", "é and �"),
    (app, "<b>", "a < b && <b>c</b>"),
    *later,
    ("imlui � test", "caf�", "é and �"),
    (app, "<b>", "a &lt; b &amp;&amp; &lt;b&gt;c&lt;/b&gt;"),
    *later,
]
if got != expected:
    print(f"the server got {got!a}, not {expected!a}")
sys.exit(any(result) or got != expected)
