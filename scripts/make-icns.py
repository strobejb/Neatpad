#!/usr/bin/env python3
# Copyright (c) 2004-2026 James Brown, Catch22 Solutions
# SPDX-License-Identifier: MIT
#
# Makes the macOS app icon, src/Neatpad/gtk/macos/Neatpad.icns, from the GNOME
# one, src/Neatpad/gtk/icons/neatpad-gnome.svg. Run it again when that changes:
#
#     python3 scripts/make-icns.py
#
# It needs librsvg's GObject bindings and pycairo (Fedora: python3-gobject,
# python3-cairo and librsvg2), and runs anywhere, so the .icns is kept in the
# repository rather than made by the macOS build.
#
import io
import os
import struct
import sys

import cairo
import gi

gi.require_version("Rsvg", "2.0")
from gi.repository import Rsvg  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "src", "Neatpad", "gtk", "icons", "neatpad-gnome.svg")
TARGET = os.path.join(ROOT, "src", "Neatpad", "gtk", "macos", "Neatpad.icns")

# Each image's type in the .icns and its size in pixels: the @2x types are the
# next size up, for Retina screens
TYPES = [
    (b"icp4", 16),
    (b"icp5", 32),
    (b"ic11", 32),
    (b"icp6", 64),
    (b"ic12", 64),
    (b"ic07", 128),
    (b"ic08", 256),
    (b"ic13", 256),
    (b"ic09", 512),
    (b"ic14", 512),
    (b"ic10", 1024),
]


def render(handle, size):
    surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, size, size)
    context = cairo.Context(surface)
    viewport = Rsvg.Rectangle()

    viewport.x = 0
    viewport.y = 0
    viewport.width = size
    viewport.height = size
    handle.render_document(context, viewport)

    png = io.BytesIO()
    surface.write_to_png(png)
    return png.getvalue()


def main():
    handle = Rsvg.Handle.new_from_file(SOURCE)
    pngs = {}
    body = b""

    for kind, size in TYPES:
        if size not in pngs:
            pngs[size] = render(handle, size)

        body += kind + struct.pack(">I", 8 + len(pngs[size])) + pngs[size]

    with open(TARGET, "wb") as icns:
        icns.write(b"icns" + struct.pack(">I", 8 + len(body)) + body)

    print(f"{TARGET}: {8 + len(body)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
