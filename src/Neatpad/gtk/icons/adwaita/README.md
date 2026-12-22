# GNOME's icons

These are from GNOME's Adwaita icon theme (adwaita-icon-theme 50.0), unchanged,
by the GNOME Project, under the GNU LGPL 3.0 or Creative Commons
Attribution-ShareAlike 3.0 (https://gitlab.gnome.org/GNOME/adwaita-icon-theme).

Neatpad compiles them in under their own names, for where there's no icon theme
with them (macOS). GTK looks in the icon theme first, so GNOME's desktop shows
its own, or those of the theme the user has chosen.

An icon GTK or libadwaita has itself (`open-menu-symbolic`, `window-close-symbolic`)
isn't needed here. To find what is: run Neatpad with `XDG_DATA_DIRS=/nonexistent`,
and look for icons that are missing.
