# Neatpad GTK4 port: structure and plan

This is the working plan for the GTK4 port. Keep "Current state" up to date as steps land.

## Decisions

Neatpad gets a GTK4 version by sharing one editor engine between thin platform front-ends, all in this repo. The work starts on Windows by refactoring TextView, with the working Win32 editor and its tests as the safety net.

- **One repo.** The core is still changing, and one test suite and CI should guard both editors.
- **Share the editor engine, not only TextDocument.** About 8k lines of TextView is mostly editor logic: cursor and selection, word and line moves, the scroll model, lazy indexing, find/replace, the filter, syntax colouring, the diff margin and recovery. Sharing only TextDocument would mean rewriting about 5k lines of subtle behavior for GTK, and the two copies would drift.
- **Windows first.** The core move and the TextView split must build cleanly and pass the tests on Windows before the Linux work starts. Split TextView in small steps, running the Win32 build and `SequenceTests.exe` after each one.
- **Each build uses its toolkit's own text unit:** `tchar_t` is UTF-16 on Win32 and UTF-8 on GTK (see Text units).
- **Balanced layout:** platform-specific code always goes in its own folder (see Repository layout).
- **Descriptive names:** `TextDocument`, `TextView`, `TextViewWin32`, `TextViewGtk`, `TextViewHost`, `TextLayout`, `TextCanvas`, `NeatpadTextView`. A brand name (NeatView, Neatext) was considered and turned down.
- **The two app shells share nothing to begin with.** Later candidates are the settings model and the recovery policy, plus the search logic if a Qt shell is added.
- **One native toolkit per desktop.** Win32 on Windows and GTK4 with libadwaita on GNOME, so neither adds a dependency there. A Qt front-end (KDE, and a route to macOS) can come later in `src/TextView/qt/` and `src/Neatpad/qt/`, so no interface is shaped by one toolkit. Qt is never shipped on Windows.
- **Commits go straight to `main`.**

## Repository layout

Each component is a folder under `src/`. Its root holds only portable code; platform code goes in `win32/` or `gtk/` (and `qt/` later).

```
src/TextDocument/            storage + text model, portable: sequence*, TextDocument*, SaveFile, Unicode, codepages
src/TextView/                portable editor engine, class TextView: cursor, selection, navigation,
                             scrolling, editing, find/replace, filter, syntax, diff margin, layout cache
src/TextView/win32/          TextViewWin32: HWND/WndProc, GDI painting, TXM_*/TVN_* messages,
                             UspTextLayout (wraps UspLib), Win32Canvas
src/TextView/win32/UspLib/   Uniscribe wrapper, moved from src/UspLib, otherwise unchanged
src/TextView/gtk/            TextViewGtk + the GObject type NeatpadTextView (neatpad_text_view_*,
                             signals), PangoTextLayout, GtkCanvas
src/FileSearch/              portable C++ behind a C interface: a folder's files found by name, and searched
src/Neatpad/                 shared app code (empty to begin with)
src/Neatpad/win32/           Win32 app (C), moved from src/Neatpad, otherwise unchanged
src/Neatpad/gtk/             GTK4 app (C); the installed binary is "neatpad"
tests/                       portable core and engine tests
tests/win32/                 textview tests that drive the Win32 window
```

- **TextDocument has no platform folders.** Its platform code is about 15 `#ifdef _WIN32` lines across a few files, and its split would be by OS (Windows/POSIX) rather than by toolkit.
- **No `src/lib`.** Shared code is named for what it is.
- Moving files doesn't break the catch22 tutorials, because the `tutorial/part-*` tags point at old commits.

## Class hierarchy and containment

Inheritance is limited to three small interfaces; everything else is composition. The platform object owns the engine, and the engine owns its documents and layouts.

```
Win32                                     GTK
HWND (window extra data)                  NeatpadTextView (GtkWidget, instance private data)
└─ TextViewWin32 : TextViewHost           └─ TextViewGtk : TextViewHost
   ├─ fonts                                  ├─ fonts
   └─ TextView (engine)                      └─ TextView (engine)
      ├─ TextDocument                           ├─ TextDocument
      └─ line-layout cache                      └─ line-layout cache
         └─ UspTextLayout : TextLayout             └─ PangoTextLayout : TextLayout
```

On Win32 the window's extra data holds `TextViewWin32`, as `SetWindowLongPtr` holds `TextView` today. On GTK the widget's instance private data holds `TextViewGtk`, which refers to the widget but doesn't own it.

**Inheritance**

```
TextViewHost   (abstract)  <- TextViewWin32, TextViewGtk
TextLayout     (abstract)  <- UspTextLayout, PangoTextLayout
TextCanvas     (abstract)  <- Win32Canvas (HDC), GtkCanvas (GtkSnapshot)
TextView       (concrete engine; not subclassed)
TextDocument   (concrete; unchanged)
```

**Ownership rules**

- The platform object owns the engine.
- The engine owns its documents and its line-layout cache.
- The host owns the fonts, so layouts refer to fonts by index, as `ATTR.font` does today.
- Nothing in the engine outlives the host.

**Why composition rather than `TextViewWin32 : public TextView`:** the engine can be tested on Linux with a fake host and layout, platform types never leak into it, and the interfaces are the whole contract between the two.

## Interfaces and call direction

The engine reaches the platform only through three small interfaces, so it includes no platform headers. They're shaped so that Uniscribe, Pango and Qt each fit without a special case in the engine.

| Interface | What it does | Win32 | GTK | Qt (later) |
| --- | --- | --- | --- | --- |
| `TextViewHost` | Holds the engine and does what it asks: invalidate rows or a rectangle (hints only: GTK redraws the whole widget), scroll pixels, set scrollbars, caret, timers, clipboard, notifications, fonts and metrics, creating `TextLayout`s | `TextViewWin32` | `TextViewGtk` | `TextViewQt` |
| `TextLayout` | One line laid out once, in the build's own text units: analyze, x to offset and back, snap, cursor and word stops, width. Font and colour runs are set at layout time; the selection is passed in at draw time, as `UspApplySelection` does today: `Draw(TextCanvas&, x, y, selection)` | `UspTextLayout` (wraps `USPDATA`) | `PangoTextLayout` (UTF-8, no offset map) | `QtTextLayout` (wraps `QTextLayout`) |
| `TextCanvas` | Created by the host for each paint: fill rect, draw a layout, margin text (line numbers), margin images (diff markers). Assumes nothing about partial repaints | `Win32Canvas` (HDC) | `GtkCanvas` (GtkSnapshot) | `QtCanvas` (QPainter) |

**Platform to engine.** The WndProc or the GTK event controllers translate input into engine calls: `OnKey(key, mods)`, `OnChar(text)`, `OnMouseDown(x, y, mods)`, `OnScroll`, `OnTimer(id)`, `OnResize` and `Paint(TextCanvas&, rect)`. They also forward the public API: `TXM_*` messages on Win32 and `neatpad_text_view_*()` functions on GTK.

**Engine to platform.** Only through `TextViewHost`, and through the layouts and canvases it creates.

**Public API.** Win32 keeps its `TXM_*`/`TVN_*` messages unchanged. GTK gets matching C functions and GObject signals, for example `neatpad_text_view_open_file()` and `::cursor-changed`.

## Text units

Each build uses its toolkit's own text unit, `tchar_t`: UTF-16 on Win32, UTF-8 on GTK, and UTF-16 again if a Qt build comes. No front-end converts offsets.

- **Document positions don't depend on it.** `TextPos` is a byte offset in the file's own encoding, so undo, recovery and the line index are the same in every build.
- **Why not one unit everywhere:** UTF-16 everywhere needs an offset map in `PangoTextLayout`. UTF-8 everywhere needs maps for Uniscribe, Qt and the Win32 messages. A unit per build needs none.
- **UTF-8 is not the old 8-bit `TCHAR` build.** That was single-byte ANSI. A UTF-8 character is 1–4 bytes, so the surrogate-pair handling becomes one character-boundary helper that works for both widths.
- **Where the width matters today:** 17 casts to `UTF16 *` (12 in TextDocument's two conversion functions, 4 in find, 1 in paint) and 7 surrogate-pair spots, mostly in `TextDocumentCoord.cpp`. With `tchar_t = char` the core already compiles, but the casts hide the width, so it would be wrong.
- **Columns:** `TextCoord::column` counts `tchar_t` units, as the view lays a line out: UTF-16 units on Win32, as the
  EDIT control does, and UTF-8 bytes on GTK, as Pango does. The GTK status bar shows characters, not bytes, so it
  converts. Character offsets (`charoffset_from_pos`) are UTF-16 units in every build, as the sequence indexes them.
- **Pango** positions are UTF-8 byte offsets, so they match. Cursor and word stops come one per character, so `PangoTextLayout` spreads them out to bytes.
- **`tchar_t` and `TCHAR` never mix in the core or the engine.** `TCHAR` stays in Win32 code and the C API. Both are `wchar_t` on Windows, so only the Linux build catches a mix-up.
- **`wchar_t` is 32-bit on Linux,** so a UTF-16 build there (Qt) uses `char16_t`.
- **Linux filenames** are bytes, UTF-8 by convention. `seqfilechar` is already the platform's own form.

## Build and CI

Visual Studio stays in charge of the Win32 build, and CMake handles everything portable plus GTK.

- **`Neatpad.sln` and the `.vcxproj` files** build the Win32 app. Tutorial readers use Visual Studio.
- **CMake** builds TextDocument, the TextView engine and the portable tests on Linux and Windows, plus the GTK view and app on Linux.
- **The source lists are duplicated** between the vcxproj files and CMake. That's accepted for now; generating the VS projects from CMake is an option later.
- **CI:** the existing windows-2022 job, plus a new Ubuntu job for core, engine, tests and GTK.
- **Warnings:** the projects build at warning level 3 without warnings-as-errors, so CI passes with new warnings. Compare the MSBuild "Warning(s)" count before and after each change.
- **Tests** split into portable core tests (`tests/`) and Win32 textview tests (`tests/win32/`). Engine tests run with a fake `TextViewHost` and `TextLayout`, on Linux too.
- **`tests/tests.h`** includes `windows.h` and `winioctl.h`, and the document and sequence tests contain about 150 Win32-isms (`TCHAR`, `_T`, `DWORD`). Split out a portable test header, and put `crtdbg` in `main.cpp` under `#ifdef`.

## Order of work

Each step is its own commit on `main`, and moves and formatting changes stay separate from behavior changes (per AGENTS.md). Build Debug and Release x64 and run `SequenceTests.exe` after every commit.

1. **Move the core into `src/TextDocument`**. Then, as separate commits, move the app to `src/Neatpad/win32` and UspLib to `src/TextView/win32/UspLib`.
2. **Add tests for what the split touches.** Today's `textview_tests` cover the `EM_*` messages, `WM_CHAR`, the filter and recovery, but no key navigation, mouse or painting. Add arrow, word and Home/End moves over surrogate pairs and combining marks, click-to-caret, and a few paint bitmap hashes (`WM_PRINTCLIENT` into a memory DC).
3. **On Windows, split TextView into the engine plus `TextViewWin32`,** in small steps:
   1. Introduce `TextViewHost`, and route invalidation, scrolling, caret, timers, clipboard and notifications through it.
   2. Introduce `TextLayout` with `UspTextLayout` behind `GetLineLayout` and the line cache.
   3. Introduce `TextCanvas`, so painting decides what to draw and the canvas draws it.
   4. Move the HWND, WndProc and message code into `src/TextView/win32/`.
   5. Replace Win32 typedefs inside the engine with portable types, as a separate mechanical commit: `TCHAR` → `tchar_t`, `ULONG` → `uint32_t` (not `unsigned long`, which is 64-bit on Linux), and likewise `UINT`, `LONG`, `DWORD`, `BOOL`, `COLORREF` and `RECT`.
   6. After each step: the Win32 build, `SequenceTests.exe` and a manual check in Neatpad.
4. **CMake, portable core tests and Ubuntu CI.**
5. **Make the core width-agnostic and prove UTF-8.** The `textchar` → `tchar_t` rename is done. Replace the surrogate-pair spots with one character-boundary helper, and add UTF-8 versions of the two conversion functions and of case-insensitive find. Ubuntu CI runs the core tests with `tchar_t = char` on UTF-8 samples (accents, CJK, emoji); Windows CI keeps UTF-16. If UTF-8 doesn't hold up, fall back to UTF-16 everywhere with an offset map in `PangoTextLayout`.
6. **The engine on Linux.** Audit the engine for ±1 offset steps that bypass the layout's cursor stops. Then build it with `tchar_t = char` and a fake host, and run its tests in Ubuntu CI.
7. **Optional throwaway GTK spike:** TextDocument + Pango, scrolling a multi-GB file. It tests Pango's speed, selection painting and control characters before `PangoTextLayout` is written. If you want it to shape `TextLayout` itself, do it before step 3.
8. **Build `TextViewGtk` and `NeatpadTextView`** on the engine.
9. **Build the GTK app in `src/Neatpad/gtk`:** first open, edit, save, find, undo and the status bar. Then options, recovery and theming one at a time. Printing was dropped: the Win32 app doesn't print either (`Printing.c` isn't used).

## Current state

- **Done:** `textchar` renamed to `tchar_t`, on `main`.
- **Done:** step 1, on Windows, as three commits on `main`:
  - The core is in `src/TextDocument`, built as the static library `TextDocument.vcxproj`. TextView and Neatpad
    reference it, and `SequenceTests` still compiles its sources directly.
  - The Win32 app is in `src/Neatpad/win32`. `release.yml` looks for `resource.rc` there first, then in
    `src/Neatpad`, so older tags still build.
  - UspLib is in `src/TextView/win32/UspLib`.
  - Debug and Release x64 build with no warnings, as before, and `SequenceTests.exe` passes.
- **Done:** step 2. `textview_tests` cover arrow, word, Home/End and up/down moves and Shift selection over
  surrogate pairs and combining marks, click-to-caret and margin clicks, and painting through `WM_PRINTCLIENT`, which
  TextView now handles. Paint hashes depend on the machine's fonts, so the tests compare paintings with each other
  rather than with stored hashes. Set `NEATPAD_PAINT_HASHES=1` to print a few, to compare builds on one machine.
- **Done:** step 3.1. `TextViewHost` (`src/TextView/TextViewHost.h`) carries redraws, scrolling and scrollbars, the caret,
  timers, the mouse position for drag-scrolling, the clipboard and notifications. `TextViewWin32` implements it in
  `src/TextView/win32`. Until step 3.4 the engine is still the window's object and owns its host. Client size, fonts
  and DCs, focus, mouse capture and cursors, the theme and the context menu still call Win32 directly.
- **Done:** step 3.2. `TextLayout` (`src/TextView/TextLayout.h`) is one line laid out: x to offset and back, snapping,
  cursor and word stops, white space, width and the selection. `UspTextLayout` in `src/TextView/win32` wraps `USPDATA`.
  The line cache (`LINECACHE`) holds layouts, and navigation, the mouse, the caret and painting use them. Still to
  move: drawing (`UspTextLayout::Draw` until `TextCanvas`), the `ATTR` run type, and the fonts, so for now the
  engine creates its layouts rather than the host.
- **Done:** step 3.3. `TextCanvas` (`src/TextView/TextCanvas.h`) is what painting draws on: rows, filled and checked
  rectangles, margin text and margin images. `Win32Canvas` in `src/TextView/win32` draws each row into a memory bitmap
  and copies it across, as before, and `TextLayout::Draw` takes a canvas. Painting draws whole rows rather than
  clipping to the update region. `OnPaint` and `OnPrintClient` make the canvas for now, and the line-number width
  is still measured outside painting with a window DC.
- **Step 3.4** is done in four parts:
  - **Done:** 3.4a. The window holds `TextViewWin32`, which owns the engine. Its WndProc, the message dispatch, the
    themed border, the context menu and focus-on-click are in `src/TextView/win32/TextViewWndProc.cpp`. The engine
    has public methods for what the messages ask.
  - **Done:** 3.4b. The host gives the view's size, focus and active state, mouse capture, the cursor shape, the caret
    width and wheel lines; the margin cursor (`racursor.h`) is in `win32/`. The index and filter slices are timed
    with `std::chrono`. Modifier keys still come from `GetKeyState`, and keys are still `VK_*` codes.
  - **Done:** 3.4c. `TextViewWin32` holds the fonts (`USPFONT`) and the image list, makes the layouts, and handles
    WM_PAINT and WM_PRINTCLIENT with a `Win32Canvas`. The engine reads font metrics, text width and image size from
    the host, and calls `FontsChanged()` to measure again. It holds no `HWND` now.
  - **Done:** 3.4d. The `EM_*` edit-control messages are in `win32/TextViewEdit.cpp`, still a `TextView` member,
    declared only on `_WIN32`. The index-as-needed lookups they use stay in the engine, in `TextViewFile.cpp`.
- **Done:** step 3.5. The engine uses `tchar_t`, `uint32_t`, `int32_t`, `bool`, `uintptr_t`, `void` and a `TextRect`
  instead of `TCHAR`, `ULONG`, `UINT`, `LONG`, `DWORD`, `BOOL`, `COLORREF`, `RECT`, `VOID` and `UINT_PTR`. Kept on
  purpose: `DWORD` for the filter's `WriteFile` counts, and `COLORREF` in `RealizeColour` and `MixRGB`, which `TextView.h`
  declares for the app. `TextView.h` and the `win32/` code are unchanged.
- **Step 4** is done in three parts. The Linux parts can't be built on the Windows machine, so they're first checked
  on Fedora or in CI.
  - **Done:** 4a. `CMakeLists.txt` builds the `TextDocument` library and `CoreTests` (the sequence, line, char and
    document groups), checked with MSVC. `SequenceTests.vcxproj` defines `NEATPAD_TEXTVIEW_TESTS` to add the textview
    group.
  - **Done:** 4b. The core tests are portable, and `CoreTests` passes on Fedora with GCC. Text is `tchar_t`, with
    `TSTR("...")` literals and `tstring`, and paths are `seqfilechar`; neither `TCHAR` nor `wchar_t` is left. Files
    are made, read and deleted with `std::filesystem` and stdio, so `SequenceTests.vcxproj` builds as C++17.
    Windows-only, behind `_WIN32`: the share-mode tests (locked files, a writer appending, growth), read-only
    attributes, the NTFS stream, the ANSI code page and the creation-time check. Windows CI builds it and
    `SequenceTests.exe` passes.
  - **Done:** 4c. `Unicode.c` has POSIX fallbacks: 8-bit text is taken as Latin-1, and case is compared with
    `towlower_l` in the C.UTF-8 locale, one UTF-16 unit at a time. `build.yml` has a `linux` job on ubuntu-24.04
    that builds with CMake and runs `ctest`.
- **Done:** step 5. Off Windows `tchar_t` is `char`, holding UTF-8, and `TCHAR_UTF8` says so. Each UTF-16 path in
  the core has a UTF-8 one beside it, compiled in both builds, so Windows CI builds the UTF-8 code too:
  - Reading decodes a character at a time to UTF-8 (`decode_utf8`), and edits and saves encode it back
    (`encode_utf8`). What isn't a character becomes U+FFFD; what ASCII (Latin-1) can't hold is saved as `?`.
  - A UTF-16 decode block never ends on a high surrogate, so a pair stays whole.
  - Case-insensitive find converts a UTF-8 pattern to UTF-16 and searches as before.
  - Column shortcuts for ASCII and UTF-16 files only apply to UTF-16 text.
  - The tests are the same in both builds: `tstr(U"...")` makes text in the build's units, `encode_text` takes code
    points, and UTF-16 file data is `char16_t`. Ubuntu CI runs them in UTF-8 and Windows CI in UTF-16.
- **Done:** step 6. The engine builds on Linux as the CMake library `TextViewEngine`, and its tests run there:
  - The engine includes no platform headers. On `_WIN32` `TextViewInternal.h` still includes `windows.h`, for the
    types of `EditMessage`, which `win32/TextViewEdit.cpp` defines.
  - Its own types replace Win32's: `TextRun` (for UspLib's `ATTR`), `TVK_*` keys and `TVSB_*` scroll actions
    (Win32's values), `TextViewFind`, `TextViewDocStats`, `TextViewRecovery`, `TextViewCursorInfo` and
    `TextViewIndexInfo`, and `TVNOTIFY_*` codes. The Win32 window converts its `TXM_*` structures, and its host
    sends `TVN_*` notifications as before. `TextViewDefs.h` holds the definitions both share, for C too.
  - The host gives the modifier keys (`Modifiers`) and system colours (`SystemColour`, by `TVSC_*` index: Win32's
    `COLOR_*` numbers). `RealizeColour` stays exported for the application, in `win32/`.
  - The filter's temp file is `TempAppendFile` (`SaveFile.h`): the same file on Windows, `mkstemp` elsewhere, in the
    build's own text. `KeepLastError` keeps `errno` and `GetLastError` over cleanup.
  - `OnText` takes typed text as a string, as an input method gives it.
  - The audit for unit steps: the engine's character and word moves stop where the layout says, and
    `TextLayout.h` now says that no stop is ever inside a character. Fixed for UTF-8: the line cache's and the
    clipboard's buffers (a byte can be 3 UTF-8 units), overwrite replacing one character with one typed character
    of any length (also a surrogate pair on Windows), and Tab-to-spaces counting characters.
  - `tests/engine_tests.cpp` drives the engine through a fake host, layout and canvas, in both builds: Ubuntu CI in
    UTF-8, Windows CI in UTF-16.
- **Done:** step 8, the GTK view, in `src/TextView/gtk`. CMake builds it as `TextViewGtk` where GTK 4 is found:
  - `NeatpadTextView` is the widget, with a C API (`NeatpadTextView.h`): open a file, the font, `TXS_*` styles, the
    caret, undo and redo, the clipboard, and signals for the engine's notifications. It holds `TextViewGtk`. It's a
    `GtkScrollable`, so a `GtkScrolledWindow` round it has the scrollbars: GNOME's overlay scrollbars, or always
    shown as Accessibility says. Its adjustments are bytes down (where the top line starts) and characters across.
  - `TextViewGtk` is the host. Timers are GLib sources, the caret is drawn over the text, and redraws are the whole
    widget. Scroll ranges set while painting wait until the frame is drawn, as GTK can't resize the scrolled window
    part way through drawing it. Paste reads the clipboard first (GTK reads it asynchronously), then the engine pastes it.
    Glyphs are at whole pixels, as the engine works in them.
  - `PangoTextLayout` lays a line out with Pango. Its stops, per character in Pango, are on each character's first
    byte only. Run backgrounds and the selection are drawn under the text; foregrounds are Pango attributes.
  - `GtkCanvas` draws on a `GtkSnapshot`. `FillChecked` is a plain fill of the two colours mixed.
  - Keys go to the engine as `TVK_*`, text through a `GtkIMContext` to `OnText`, and Ctrl+A/C/X/V/Z/Y to the
    widget's own calls. The mouse, the wheel (a notch is 120, as on Win32) and focus go to the engine too.
  - `tests/gtk/textview_demo.c` shows the widget in a window; `--screenshot FILE.png` saves what it draws.
    `tests/gtk/gtk_tests.cpp` tests the Pango layout's stops and the widget, with real fonts: Ubuntu CI runs them
    under Xvfb.
  - Not yet: the theme's colours (a light palette for now), margin images, the context menu, more than one
    font, and saving.
  - Since then, the input method's text being composed (its preedit) is drawn at the caret, underlined, over
    the text after it rather than pushing it along, and the input method is told where the caret is, for its
    candidates; a click drops what's being composed. A test can compose with GTK's own input method's
    Ctrl+Shift+U (`gtk_im_context_filter_key`), as GNOME's does too. Win32 gets the system's composition window
    beside the caret, from `WM_CHAR`, as before.
- **Done:** step 9, the GTK app: `src/Neatpad/gtk/neatpad.c`, built as `neatpad` where libadwaita is found.
  Its files, one for each feature, share a window's `Editor` and their functions through `editor.h`:
  `neatpad.c` (the application), `window.c` (a window, its menu and actions, the folder panel's place),
  `files.c` (open, save, close, other programs' changes), `recent.c`, `search.c` (find, replace, go to line),
  `statusbar.c` (and the zoom), `appearance.c` (style, palette, CSS, the desktop's font) and `syntax.c`, beside
  `sidebar.c`, `recovery.c`, `preferences.c` and `palette.c`.
  Step 7, the Pango spike, wasn't needed.
  - **Done:** the first cut. A libadwaita window per document: open, save and save as (GTK's file dialogs), a
    question before closing or opening over unsaved changes, find (next, previous, wrapping), undo
    and redo, and a status bar with the caret's line and column (in characters) and the encoding. Files given on
    the command line each open a window. The widget gained `new_file`, `save_file`, `get_modified`,
    `get_encoding` and `find`, and its column counts characters (`TextView::CursorCharColumn`).
  - Rows start and end on whole device pixels, so a fractional display scale draws no lines between them.
  - **Done:** the first UX pass. The text has no padding above it, as in Text Editor;
    the selection margin, always shown and 12px wide, is the space at its left, and 12px pad its right (Text
    Editor's margins scroll with the text, which the line-based scroll model can't do cheaply). Open is a split button with recent
    files (GNOME's list, those Neatpad opened or saved), each with its folder and a button to remove it, as Text
    Editor shows them. The main menu has Find, Replace and Go to Line in a
    section. The view has a context menu as on Win32, without its two edit-control items that do nothing.
    Replace is a second row in the find bar; Go to Line (Ctrl+G, as on Win32, or Ctrl+I, as Text Editor) is a bar
    of its own. Ctrl+N is a new document in the window, as Win32's New, and Ctrl+Shift+N a new window.
  - **Done:** the style and preferences. The text takes the colours of GtkSourceView's Adwaita and Adwaita Dark
    schemes (`neatpad_text_view_set_scheme`), with the selection in the accent colour (libadwaita 1.6; Adwaita
    blue before), and follows libadwaita's style. The main menu starts with a style switcher (follow the system,
    light, dark) and the zoom (out, reset, in), as Text Editor's.
    Keyboard Shortcuts (Ctrl+?) is libadwaita's `AdwShortcutsDialog`, from `src/Neatpad/gtk/shortcuts-dialog.ui`
    (libadwaita 1.8 on; older builds don't have it). Preferences has the font (fixed-width only), line numbers, current line,
    highlighting changes, tab width, spaces for tabs and auto-indent. Settings are a `GKeyFile`,
    `~/.config/catch22/neatpad/settings.ini`, and apply to every window as they change.
  - **Done:** recovery and Restore Session, as the Win32 app's recovery (`src/Neatpad/gtk/recovery.c`). Each
    document's unsaved state goes to a store of its own in `~/.local/state/catch22/neatpad/recovery` once edits
    pause (1.5 seconds, or 10 at most), and before a save replaces what it refers to. A store is locked (`flock`)
    while a window has it, and marked `clean` when there's nothing to restore. With Restore Session (on by
    default) a window closes with its unsaved changes kept as a session, as Win32 Neatpad and GNOME Text Editor do.
    Without it, closing asks to save or discard. Discard Changes (the main menu, as Text Editor's) goes back to
    the file as saved, or an empty document, and drops what was kept. A file's kept changes come back as it opens,
    however it's opened.
    Started without files, Neatpad opens the document last worked on: the newest of the kept changes and the recent
    files. Started with files, it opens just those. Unsaved documents the recent files don't bring back (untitled,
    or for a file not listed) head the recent list, to restore or discard.
    Use System Font follows GNOME's monospace font, read through the settings portal (also from a Flatpak), or
    GNOME's own settings where there's no portal. The engine's recovery state is
    now tested on Linux too.
  - **Done:** a banner (`AdwBanner`) for what Win32 Neatpad's notification bar says: recovered or restored changes
    (Revert to Saved, or Discard Document), recovery data that can't be written, another program changing the file
    (Reload) or deleting it, and following it.
  - **Done:** file watching and Follow File. A `GFileMonitor` says when to look at the file, and its size and time
    say whether another program changed it, as Win32's once-a-second check does, so Neatpad's own saves aren't
    news. Follow File (a check item in the main menu, as `AdwBanner` has one button) opens the file read-only at
    its end and takes in what's appended; Stop, or a file rewritten shorter, opens it as usual. Linux has no
    share-mode locks, so a file another program is writing doesn't open read-only, as it does on Windows. Growing
    a document is now tested on Linux too.
  - **Done:** the status bar has Win32's panes, in its order: the caret, the document's size or the selection's,
    the index link, the zoom, the line endings (", mixed" when there are others) and the encoding. Zoom is as
    Win32's: 10% steps from 10% to 500%, Ctrl and the wheel, plus, minus or 0. The zoom pane shows only while the
    zoom isn't 100%, and a click resets it. Preferences can hide the status bar.
  - Printing isn't planned: the Win32 app doesn't print either. If it's wanted, both apps can add it together,
    drawing pages with the engine's painting.
  - **Done:** the caret blinks as GNOME's settings say (`gtk-cursor-blink`, its time and timeout), shown again as
    it moves. `scripts/install-dev-desktop.sh` installs a desktop entry and icon for the build in this checkout,
    named for the app ID (`net.catch22.Neatpad`), so GNOME shows it in the app grid, the dock and Open With. The
    icon is `src/Neatpad/gtk/icons/neatpad-gnome.svg`.
  - **Done:** Win32's View menu, as a section of the main menu: Line Endings (normalize, convert to CRLF, LF or CR,
    in the selection or the whole document; show them all or only mismatched ones). Preferences has Highlight Long
    Lines and its column, and Change Indicators. Recent files can be cleared, and Ctrl+Shift+R opens the
    previous one, as on Win32. A new document's line endings are the platform's: LF off Windows.
  - **Done:** the line endings and encoding panes of the status bar are menu buttons: Line Endings, and Save
    with Encoding (Save As's encodings, the document's checked; Save As, with the one chosen).
  - **Done:** the document's information (`info.c`), a window of its own from the header bar's (i) button
    (`win.info`), not modal, closed with Esc or with its document's window. It's laid out as GNOME's properties
    dialogs (cards of rows): the file's name and folder (a click copies the path), then the language, the encoding
    (picked to Save As with it) and the line endings (picked to convert them; Normalize while they're mixed; Show
    All Line Endings), as combo rows, then the size, the lines (counted so far, with the index link until they all
    are) and the characters. It isn't a popover: GTK loses a popover's grab once a popup inside it has closed, so
    it then stays open. The language can be picked, for a file whose name
    no definition matches (`neatpad_text_view_set_syntax`): it stays until another document replaces this one,
    and over Save As unless the new name is one a definition is for.
  - **Done:** Extra Line Spacing in Preferences, as Win32's option. The selection margin is always shown, and the
    change indicators are drawn in it. Preferences is grouped as
    Appearance, Margin, Indentation, Highlighting, Filter and Behavior, with Restore Defaults at the bottom (not the
    style or the line endings shown, which are the main menu's). The find bar highlights
    every match as it's typed, and Filter shows only the lines that match (a Highlight/Filter toggle group with
    Win32's two icons, compiled in as a GResource; linked toggle buttons before libadwaita 1.7), with Preferences' context lines round
    them, as Win32's search bar does. Matches regardless of case are highlighted in UTF-8 too: the engine compares
    them as UTF-16, as find does.
  - **Done:** search options. The find bar and Find in Files share Match Case (Alt+C) and Match Whole Word
    (Alt+W), a menu under a cog button in each bar, in the accent colour while one is on. A whole word has no word
    character before it, if it starts with one, nor after it, if it ends with one: a word character is an ASCII
    letter or digit, an underscore, or any character outside ASCII (`TextDocument::is_word_unit`), the same in
    find, replace, highlighting, filtering and `FileSearch`. Win32 has it in its search bar's
    options menu (`TEXTVIEWFIND.wholeword`).
  - **Done:** regular expressions, with no mode to set: while Regular Expressions (Alt+R, the third
    search option, on at first) is on, a search starting with `/` is one, its closing `/` optional
    (`/\d+` or `/\d+/`); off, `/` is plain text. The search box shows it: GTK's magnifier becomes `.*`
    in the accent colour, Win32's box has `.*` at its right; an invalid one is in the error style (red,
    and GTK's tooltip says why) and finds nothing. They're ECMAScript's (`std::regex`, so Win32 has them
    too, in UTF-16), matched within a line, in its first MB: `^` and `$` are a line's ends. Replace
    has their groups (`$1`, `$&`). All of it is `src/TextDocument/TextRegex.cpp`, which `find_text`,
    `filter_lines`, `replace_all`, the view's highlighting and its single Replace call when their
    `regex` flag is set (`TEXTVIEWFIND.regex`, `NEATPAD_MATCH_REGEX`); Find in Files compiles its own
    (`FILESEARCH_REGEX`). The options button is in the accent colour while the options aren't as at
    first. The find bar's Replace button is Re_place, as Alt+R is the option.
  - **Done:** palettes, in place of Win32's colour for each display item: Preferences picks one, as Text Editor
    picks a style scheme. Adwaita (following the style and the accent colour), Classic (Win32 Neatpad's colours),
    GitHub, Solarized, Catch22 (a warm plum after LaserWave), Moondial (a deep blue-violet) and Turbocxx
    (indigo with pale yellow text), the last three dark only, are built in, and `.palette` files in `~/.config/catch22/neatpad/palettes` add more. Every
    palette, Adwaita's too, is a `.palette` file in `src/TextView/palettes`, whose `README.md` is the format:
    shared colours, then `[light]` and `[dark]` ones, and syntax styles likewise. A colour can be the accent, or
    another colour's key, at a percentage over the background. The engine reads them (`TextPalette.cpp`), so
    Win32 can too; the GTK view compiles the built-in ones in. What a palette leaves out is Adwaita's: in its
    own style, for a palette with only light or only dark colours, so a dark one has dark syntax colours.
  - **Done:** a palette editor (`palette-editor.c`), GTK only: the edit button on Preferences' Palette row closes
    Preferences and opens a panel at the window's right (Escape or its close button closes it). The text shows
    the palette as it's edited. At the top are its name, with a list of the palettes to edit another (after asking about unsaved changes), and a switch for what's edited: both styles (`[palette]`
    and `[syntax]`), light or dark (their own sections; a palette with only one style's colours edits that one
    in both). A light or dark style follows the window's as it changes, and a palette chosen in Preferences
    is the one edited. Below is every colour and kind of syntax, grouped, each with its swatch and an icon for where its
    colour comes from; Override says whether the section being edited sets it, and what it doesn't set is shown but can't be changed until Override is on. The list keeps to what's worth choosing:
    the text colours under the current line, a match, long lines and an unfocused selection, and the change
    indicator's background, are left to the palette file. `margin` is the line numbers' background too. The colour is typed (a palette
    value: `#rrggbb`, another key, `accent 30%`) or picked on a saturation and value square and a hue bar, with
    bold and italic for syntax, and its contrast shown (WCAG 2's ratio and APCA's Lc) with what it's read on.
    The palette's `window` and `window-text` colour the header bar and the bars below the text (libadwaita's
    colours, overridden for the window), and the folder panel unless it has its own; Win32 doesn't read them
    yet. A colour applies as it's typed, once it's whole. The caret selects what the character at it is
    coloured by, as it moves (not as the palette lays the text out again): `neatpad_text_view_palette_key_at_caret`,
    over `TextView::PaletteKeyAt`. The eyedropper beside the colour takes
    one from anywhere on the screen, with the desktop's own picker (an app can't read the screen on Wayland): the
    portal's `PickColor`, GNOME Shell's, or on macOS AppKit's `NSColorSampler` (`macos.m`). It shows where the
    portal has version 2 of its Screenshot interface. Save writes it to the user's folder, keeping its comments, as a palette of its own
    if it's been renamed, and chooses it; Revert goes back to the file, and Restore Built-in (a trash can) removes the user's
    copy of a built-in palette.
  - **Done:** control characters (but tabs) show as on Win32: their code in hex, in a rounded box of the text's
    colour, which Pango keeps a shape's room for. A NUL no longer ends a line: Pango is given a space in its place.
  - **Done:** Save As chooses the encoding and line endings, as Win32's Save As does. `GtkFileDialog` can't add
    choices, so Save As is a `GtkFileChooserNative` (deprecated, as GNOME Text Editor's is), which the portal shows.
    UTF-8's byte-order mark is an encoding of its own there, as a choice can't be a check box for one encoding.
    Saved another way, the document opens again as the file now is, and its recovery store starts afresh.
  - **Done:** files another program writes in place. Linux can't stop it (its locks are advisory), so files
    under 16 MB are read into memory and closed, as Win32's do (16 MB in both, not a setting). A longer one is read from a
    copy-on-write clone (`FICLONE`, on btrfs and XFS: Fedora's default), an unnamed file (`O_TMPFILE`) in its
    folder, so writes to the file don't change the document. The file stays open beside it, for recovery to
    know it by. Elsewhere (ext4, a folder that can't be written) it's read from the file, as before. A test
    makes the change and runs where the temp folder can clone: set `TMPDIR` to a folder on btrfs.
  - **Done:** files dropped on a window open: the first in that window, as Win32's, after asking about unsaved
    changes; the rest each in a window of its own, as the command line's.
  - **Done:** Shift+F10 and the Menu key show the view's context menu at the caret, as GTK's text views do.
  - **Done:** a folder panel (`src/Neatpad/gtk/sidebar.c`), hidden until Open Folder (the top of the recent
    files, or Ctrl+Shift+O). It's a tree of the folder's files (`GtkTreeListModel` over a `GtkDirectoryList` for each
    folder, read as it opens and watched), folders first, with hidden and backup files left out unless Show Hidden
    Files (its menu, or Ctrl+H in the panel) says. A click opens a file in the window, after asking about unsaved
    changes, and Ctrl+click opens it in a window of its own (a folder, in a new window's panel); the window's file is highlighted, and the folders it's
    in have their icons in the panel's text colour. An open folder shows an open folder's icon. A row's context menu (a right
    click, or its ⋮ button, shown as the pointer is over it) makes a new file (and opens it) or folder in a folder, opens a file here or in a new window, opens a folder in
    Files or shows a file there (Ctrl+Alt+R shows the window's file), and copies the path. The panel's own
    menu is the open folder's, its sections in the same order, with Go to File and Find in Files above them and
    the panel's own commands below. It sits
    between the header bar and the status bar, in a `GtkPaned` whose splitter sizes it (libadwaita's split views
    can't be dragged), its background the window's colour, as the header bar's and the status bar's, and its text and icons the line numbers' colour,
    unless the palette gives `sidebar`, `sidebar-text`, `sidebar-icon` and `sidebar-icon-active` (the folders the window's file is in; GitHub's is a shade of its text's background). F9 or the
    status bar's first button (there once a folder is) shows and hides it. Its menu also opens another folder, or the folder in Files
    (`GtkFileLauncher`). Go to File (Ctrl+P, or the panel's menu) finds a file in the folder by part of its name, as VS Code's Quick
    Open does: `src/FileSearch/FileFinder.cpp`, portable C++ for Win32 too, reads the folder (`std::filesystem`, in a
    thread) and ranks the matches. Find in Files (Ctrl+Shift+F, or the panel's menu, `searchfiles.c`) is a bar
    like the find bar, in its place, with the files to search below the text as the find bar has Replace (names
    as `*.c`, paths as `src/*.c`, folders as `build/`, `!` to leave out): while it's open the panel shows the matches, under their files, in the
    tree's place, and closing it brings the tree back (and hides the panel again if it was hidden). Enter and the
    arrows go to the next or previous match, opening its file. `src/FileSearch/FileSearch.cpp`, portable too,
    searches the files on disk in a thread: UTF-8, ASCII and UTF-16 with a byte-order mark, not binary files or
    ones over 32 MB, at most 2000 matches. Both list what `.gitignore` leaves out last and dimmed, Find in Files under a heading of
    its own, rather than hiding it. They apply `.gitignore`s as git does: each in its folder, those of the
    repository the folder is in above it, and in a repository inside it (a folder with `.git`) only its own. Settings keep the folder, its width and
    whether it's shown, for the next start, with Preferences' Remember Last Folder (off at first, as Win32's); only
    a plain start's window or a file's keeps its folder for that, not a new window's. The last five folders opened
    in the panel are listed under Open Folder in the recent files (`recent-folders`, as Win32's), and Clear clears
    them too.
  - **Done:** CMake installs the app: `neatpad`, its desktop entry, its AppStream data
    (`net.catch22.Neatpad.metainfo.xml`, in `src/Neatpad/gtk`) and its icon. ctest checks the entry and the
    AppStream data where `desktop-file-validate` and `appstreamcli` are installed.
    `scripts/install-dev-desktop.sh` still installs an entry for the build in a checkout.
- **Done:** shipping. The Flatpak manifest (`src/Neatpad/gtk/net.catch22.Neatpad.yml`) has access to the host's
  files (`--filesystem=host`), so large files aren't read through the document portal and the clone still works.
  Flathub doesn't take apps with AI-assisted code, so each `v*` release has a Flatpak bundle,
  `neatpad-vX.Y.Z.flatpak`, beside `neatpad.exe` and a zip of it.
- **Done:** syntax colouring in the engine and the GTK app. Definitions are `.syntax` files in
  `src/TextView/syntax`, whose `README.md` is the format's reference: `SyntaxParser.cpp` reads one and
  `SyntaxLexer.cpp` colours a line by it, from the state the line before ended in. Painting keeps some of those
  states, which the line cache's reset forgets; a document over 1 MB, or a language whose lines carry no state
  (a log), colours each line on its own. The GTK app compiles the definitions in as a GResource (C and C++, Java,
  JavaScript, TypeScript, JSON, HTML and XML (CDATA too), CSS, SCSS, INI, TOML, YAML, WebAssembly text, Rust, Python, shell, q22 Strata, C#, Go, Lua, SQL,
  assembly, diffs, CMake, Makefiles, Dockerfiles, git's ignore files, PlantUML, Mermaid, logs and Markdown, with its YAML front matter and Hugo's and Jekyll's template
  tags) and chooses one by the file's name. A rule `at file-start` matches only on the file's first line: Markdown's
  front matter, and JavaScript's and TypeScript's `#!`. Each kind of text has a style, a colour and bold or italic,
  from GNOME's palette for light and dark, or a palette's `syntax-KIND` keys. C colours punctuation (bold),
  functions (a word before `(`) and declared types (a word before another word, as `BOOL fChecked`). The GTK app
  also reads the user's `.syntax` files from `~/.config/catch22/neatpad/syntax`, which can replace a built-in one
  by its name.
- **Done:** syntax colouring and palettes in the Win32 app: the definitions are RCDATA (`syntax.rc`), the palettes
  resources of their own type, `PALETTE`, named by their file names. Since then, as the GTK app has them: Match Whole Word in the search bar's options menu (saved as
  `SearchWholeWord`); a status bar pane with the language (or Plain Text), whose menu picks another
  (`TextView_SetSyntax`), kept until another document opens and over Save As unless the new name is one a
  definition is for; and the user's own `.syntax` files, from `%APPDATA%\Catch22\neatpad\syntax`, read as
  Neatpad starts (`Syntax.c`), each checked, which replace a built-in one of the same file name.
- **Done:** the folder panel on Win32 (`src/Neatpad/win32/Sidebar.c`), as the GTK app's: Open Folder (File menu,
  Ctrl+Shift+O, `IFileOpenDialog`), then a tree view of the folder left of the text, its right edge a splitter.
  Folders come first, in Explorer's name order. Its icons are symbolic, as GNOME's: glyphs of the Segoe Fluent
  Icons font (Segoe MDL2 Assets on Windows 10) drawn at the screen's DPI (`SidebarIcons.c`), dim but for the
  folders the window's file is in, or the system's icons without the font, as high as the text. Rows are spaced
  as GNOME's, in Explorer's theme, with a 1 px splitter line. The panel takes the palette's colours as the GTK
  app's does (`sidebar` and `sidebar-text`, or the text's background and the line numbers' colour), and on a dark
  background Explorer's dark theme (`DarkMode_Explorer`, which isn't documented), as the text view's scrollbars
  do. A folder is read as it opens, and a thread
  (`FindFirstChangeNotification`) has the open ones read again as the folder changes, keeping what's open and
  selected. Hidden files and backups are left out unless Show Hidden Files (its menu, or Ctrl+H in the panel). A
  click opens a file, after asking about unsaved changes, and Ctrl+click opens it in a new Neatpad; the window's
  file is selected. A row's context menu makes a new file (and opens it) or folder, its name typed in the tree,
  opens a file here or in a new window, shows it in Explorer, and copies the path; the folder's own menu adds Open
  Folder, Show Hidden Files and Close Folder. Ctrl+Alt+R shows the window's file in Explorer, and F9 (View, Folder
  Panel) shows and hides the panel. The width and Show Hidden Files are kept in
  settings.ini. `FileSearch` is built into the Win32 app, with UTF-8 path helpers (`Utf8.c`), for Go to File and
  Find in Files. A folder opens in a new Neatpad (Ctrl+click, Ctrl+Enter, or Open in New Window in its menu), an
  empty document with that folder in its panel: `Neatpad.exe -folder <path>`, which, as `-new`, doesn't restore
  the last session; Ctrl+click on a file is `-folder <path> <file>`, the file beside the same folder. As in the GTK
  app, a plain start shows no folder unless Preferences' Remember Last Folder is on (it's off at first); only a plain
  start's window or a file's keeps its folder for that, not a `-new` or `-folder` one. File > Recent lists the
  last five folders opened in the panel above the files (with a folder icon, each opening in the panel), and Clear clears
  both. As in the GTK app, the unsaved documents kept that the recent files don't bring back (untitled, or for a
  file not listed) head the files, each with a pencil icon, its file (or Untitled) and when it was kept; picking
  one asks about the window's own changes, then restores it. A file's kept changes come back as it opens, however
  it's opened; if the file has changed since, they're discarded and the notification bar says so. Win32's menu
  has no button to discard one: it's restored, then File > Discard Changes.
- **Done:** overlay scrollbars on Win32, as GNOME's: OverScroll, in the manner of Cool Scrollbars
  (`src/Neatpad/win32/chrome/OverScroll.md` is the API), the Win32 scrollbar calls prefixed `OverSB_`. A bar is a child window over the
  content, a thin thumb as it scrolls that fades once it stops, wide with a track as the pointer nears it, in any
  colours. The text view's bars are OverScroll's, in the palette's colours, with 12px at its right as GTK's, which
  the bar sits over; the folder panel's tree has one too (`OverSB_AttachControl`), its own bar cut off by a box
  round it. The thumb's arithmetic is tested in `SequenceTests`.
- **Done:** the Win32 chrome in the palette's colours (`src/Neatpad/win32/chrome`: `Chrome.c`, `ChromeStatusBar.c`,
  `ChromeMenu.c`, beside OverScroll, which the app builds and the text view's library calls), opted
  into with two calls and turned off with `NEATPAD_CHROME` or `chrome=false` in settings.ini: the title bar dark
  on a dark palette, and on Windows 11 in the panels' colours (DWM's attributes); the status bar painted as GNOME's,
  over the common control; the notification bar in libadwaita's warning colour over the panels', as the GTK
  app's banner, its buttons dark on a dark palette; the menu bar drawn through the frame's undocumented `WM_UAHDRAWMENU` messages, and the
  popup menus Windows' dark ones through uxtheme's unnamed `SetPreferredAppMode`, where they're there.
- **Done:** Go to Line on Win32 is a bar in the search bar's place (`GotoBar.c`), as the GTK app's: Ctrl+G or
  Ctrl+I, a line number, Go (or Index File for a line not indexed yet), what it has to say beside it, and Escape
  back to the text. The Go To dialog is gone.
- **Done:** Go to File on Win32 (`GotoFile.c`), as the GTK app's: Ctrl+P, File > Go to File or the folder panel's
  menu, a popup over the top of the text as VS Code's Quick Open, the folder read in a thread each time it shows,
  the best 50 matches with the letters that matched in bold, and the files `.gitignore` lists last and dimmed.
- **Done:** Find in Files on Win32 (`FindInFiles.c`), as the GTK app's: Ctrl+Shift+F, Edit > Find in Files or the
  folder panel's menu, a bar in the search bar's place with the files to include below the text, and the matches in
  the folder panel's place while it's open (`SidebarShowResults`), under their files, the ignored ones last.
- **Done:** the Win32 status bar's panes as GNOME's (`StatusMenus.c`): the line endings' menu (View > Line
  Endings' items), the encoding's (Save with Encoding: Save As with the one picked), the language's, and the zoom
  pane resets it. With the chrome they have a rounded fill under the pointer and while pressed.
- **Done:** View > Style on Win32, as the GTK main menu's style switcher: Follow System, Light and Dark (radio
  items), applied at once; below them the palettes, as Preferences lists them
  (Custom only where there are saved colours). Classic and Custom have no dark colours, so the styles are greyed
  out while one of them is picked. The palettes are listed as the GTK app lists them
  (`Palettes.c`): the `PALETTE` resources and the user's `.palette` files in `%APPDATA%\Catch22\neatpad\palettes`
  (which replace a built-in one of the same file name), each named by its `[palette] name=`, Adwaita first, then
  by name, and following the styles if it has `[dark]` colours. A palette added to `syntax.rc` needs no code. The
  palette is kept as its id; one no palette has (another Neatpad's) shows Adwaita, and stays in settings.ini until
  another is picked. With the chrome the three styles are GNOME's switcher, a row of
  round swatches (`chrome/ChromeStyleSwitcher.c`, `CHROME_STYLESWITCHER`): a click on one, or Left and Right then
  Enter, applies it, and the menu stays open, repainted in the new colours, as GNOME's does. A message filter, set
  only while that menu is open, takes the row's clicks before the menu sees them, at
  the position Windows gives each message (a real click's isn't in the menu window's client area).
- **Done:** the document's information on Win32 (`InfoWindow.c`), as the GTK app's: an (i) at the menu bar's right
  (a right-justified item, drawn as the icon font's glyph with the chrome, `ChromeMenuBarIcon`, and the text Info
  without it) shows a popover under it, in the palette's colours: the file's name and folder (a click copies the
  path), a card of the language, encoding and line endings (each opens the status bar pane's menu, below it), and a
  card of the size, the lines (with the index link) and the characters. Escape, a click outside or another window
  taking the activation closes it; Tab and the arrows move between what can be clicked, and Enter or Space clicks
  it. It's drawn rather than made of controls, so screen readers don't read its rows yet. A cog at the (i)'s right opens
  Preferences, drawn the same way.
- **Done:** Help > About on Win32 (`About.c`), as the GTK app's `AdwAboutDialog`: the icon at 128px, the name, the
  developer and the version (the version resource's) as a pill, then rows: Website, and Credits and Legal, pages of
  their own with a back button. It's a dialog of real controls (statics in the palette's colours, owner-drawn
  buttons for the rows, over painted cards), so Tab, Enter, Escape and screen readers work; without the chrome it
  takes the system's colours. The old `IDD_ABOUT` is gone.
- **Done:** Keyboard Shortcuts on Win32 (`Shortcuts.c`, Ctrl+? or Help > Keyboard Shortcuts), as the GTK app's
  `shortcuts-dialog.ui`: its sections in its order, each a heading over a card of rows, the keys as keycaps, only
  what Win32 has and in its own keys. The rows come from one table, and are static controls named for their action
  and keys, so screen readers read them. It's a window of its own, as GTK's is, and scrolls with an overlay bar
  when it's taller than 80% of the screen.
- **Done:** the Win32 app's settings are in `%APPDATA%\Catch22\neatpad\settings.ini`, in the GTK app's format
  (GKeyFile's: UTF-8, its escapes and lists) and its `[editor]` keys where the GTK app has the setting, so the
  file is the same on both. `IniFile.c` reads and writes such files, with an API like Win32's profile functions
  but on a file opened once: `IniOpen` reads it and locks it from other Neatpads, `IniGet*` and `IniWrite*`
  change it in memory, `IniSave` writes it in one step (a temp file moved over it), keeping comments and keys it
  doesn't know. `Options.c` keeps its setting names and a table of their keys. The registry isn't read for
  settings any more, and older settings aren't brought over; only Explorer's "Open with Neatpad" is still there.
  Settings are saved as they change (Preferences, the View menu, the style and palette, the folder panel, recent files),
  as the GTK app's are, and again on exit. Recovery data is in `%APPDATA%\Catch22\neatpad\recovery`, as the GTK
  app's is in `~/.local/state/catch22/neatpad/recovery`; what was in `%LOCALAPPDATA%\Neatpad\Recovery` is moved
  there once. Long Lines and Highlight Modified Text are off at first. As in the GTK app, the selection margin is
  always shown (its setting is gone), there's no Save on Exit (settings save as they change), the in-memory limit
  is 16 MB rather than a setting, and Preferences has Restore Session (`restore-session`, on at first):
  off, closing a window with unsaved changes asks to save or discard them, and a discarded document's recovery
  store goes. New, Close and opening another file always ask, in both apps.
- **Done:** View > Preferences on Win32 (`Preferences.c`, Ctrl+,), as the GTK app's `AdwPreferencesDialog`, in
  place of the tabbed Options dialog: one page that has the GTK app's groups in its order (Appearance, Margin, Indentation, Highlighting, Filter, Behavior), each a
  heading over a card of rows, then Windows (Explorer's "Open with Neatpad") and Restore Defaults. A row is a real
  control, the whole row clicked as GTK's are: a check box drawn as a switch (custom draw, so screen readers read
  a check box), an owner-drawn button for a choice, or a label, a number to type (Up and Down step it) and its - and + buttons. The
  font is picked with `ChooseFont`, fixed-width only, as GTK's font dialog. Each change applies at once and is saved, with no OK or Cancel; Escape closes it. Restore
  Defaults asks first, then sets what Preferences shows as it was at first, as the GTK app's. There's no Use
  System Font (Windows has no monospace font setting) and no style, which is View > Style's, as in GTK, nor the
  palette, which View > Style lists too (GTK's Preferences has it, as its main menu doesn't), so Restore Defaults
  leaves both. The window is in the palette's colours, its title bar too; without the chrome it takes the
  system's. The rows are on one page, a child window that the view moves up and down as it
  scrolls: Windows moves what's drawn, and what comes into view is drawn at once, off screen first (buffered
  paint), with nothing erased. The Keyboard Shortcuts window scrolls the same way. `OptionsFont.c`, `OptionsDisplay.c`, `OptionsMisc.c` and their dialogs are gone.
- **Done:** the GTK app builds and runs on macOS, with Homebrew's GTK 4 and libadwaita. It's the same app, with
  little of its own:
  - TextDocument's POSIX file code builds there: a file's time is `st_mtimespec`, and a long file is read from an
    APFS clone (`fclonefileat`), as Linux reads from a `FICLONE` one. Case is compared in the first UTF-8 locale
    there is, as each system names it differently.
  - Icons: macOS has no icon theme, so the app compiles in GNOME's Adwaita icons it shows, under their own names
    (`src/Neatpad/gtk/icons/adwaita`, with their licence), GTK's own small ones (the chevrons, the menus) too, as
    GTK's built-in copies aren't drawn as Adwaita's. GTK looks in the icon theme first, so GNOME still shows
    its own, or the theme the user chose. To see what's missing: run with `XDG_DATA_DIRS=/nonexistent`.
  - Sizes: libadwaita's are GNOME's, roomier than a Mac's, and the system font stands taller. The CSS is in
    layers, as GTK's provider priority, not selector specificity, decides between sheets:
    - libadwaita (theme priority), then on a macOS display only `src/Neatpad/gtk/macos-base.css`
      (`APPLICATION - 1`): its controls at a Mac's sizes, in general rules only (buttons, entries, toggles,
      switches, header bars, rows, sidebar lists, menus, popovers, dialogs), and icon buttons square. Being
      above libadwaita, a broad rule there (`button { padding }`) also overrides libadwaita's special cases
      (`button.circular`, a toggle group's toggles), so each needs its own rule there.
    - The app's own CSS (`APPLICATION`), on every platform: `app_css` (`appearance.c`) for its look, and no
      sizes; `app_sizes_css(control)` for its widgets' sizes (the find and go-to bars, the banner, the status
      bar, the recent files' rows), written as tuned on GNOME beside libadwaita's 34px controls and scaled by
      the platform's control height over 34: 34 on GNOME, so the sizes are as tuned, and `MACOS_CONTROL`
      (`neatpad.c`, 28) on macOS, which also sets the entries' height there. A size for the app's own widgets
      goes in `app_sizes_css`, not `app_css`, so the Mac gets it too.
    - `src/Neatpad/gtk/macos.css` (`APPLICATION + 1`), on macOS only, for the few of the app's widgets that
      are a Mac's own: the folder panel's rows as a Finder sidebar's, its icons and chevrons at 14px, and
      Preferences' page margins.
    - The find bar's two rows are as wide as each other (a size group), so the entries start level whatever
      the buttons and fonts measure. `macos-base.css` was written against libadwaita 1.10's nodes and sizes:
      after an upgrade, look at the bars, Preferences and the menus on a Mac.
  - The cursor after a popover: a menu is a window of its own, and once one closes with the pointer still over
    the window, macOS sends no entered event, so GDK goes on thinking the pointer is over the menu and leaves
    the arrow (GTK 4.24). `src/Neatpad/gtk/macos.m`, the only Objective-C, posts one, as GDK does for a window
    that appears under the pointer, once the mouse button is up. It's a GTK bug, worth reporting; then this can
    go. CMake builds it, and links AppKit, only on Apple.
  - CMake builds `Neatpad.app` there (`src/Neatpad/gtk/macos/Info.plist.in`), with its icon, `Neatpad.icns`,
    made from the GNOME one by `scripts/make-icns.py` and kept in the repository, as it needs librsvg;
    `cmake --install build --prefix /Applications` puts it there. The app's icon is in its resources too, for
    the About dialog where no icon theme has it. The bundle uses Homebrew's libraries where they are, so it
    runs where they're installed; one to give away would carry them (and be signed).
  - Keys are a Mac app's, with Command. GTK's `<Primary>` is Control on macOS too (GTK 4.24), and Command comes
    as Meta, so the app's shortcuts are registered with `<Meta>` there (`set_accels` in `neatpad.c`, `PRIMARY` in
    `primary.h`), and Ctrl+click is Command+click (`PRIMARY_MASK`). Command+H is the Mac's Hide (GTK's own
    shortcut there), so Replace is Command+Option+F and the folder panel's Show Hidden Files is Command+Shift+.,
    as Finder's. Keyboard Shortcuts is the app's own action there (`action_shortcuts`), which shows
    `shortcuts-dialog.ui` with `<Primary>` made `<Meta>`, so its keys show Command. The text takes the Mac's own moves (`mac_key` in `NeatpadTextView.cpp`): Option+arrows and
    Option+Backspace or Delete by word, Command+Left and Right to the line's ends, Command+Up and Down to the
    document's, Command+Backspace to the line's start, and Control+A and Control+E as Cocoa's. Option makes
    another character of a key (Option+W is ∑), so `on_option_key` in `window.c` looks a shortcut with Alt up
    by the key without Option. PC keys are left to a remapper such as Karabiner, whose usual PC-style rules
    give these, with Ctrl+H made Command+Option+F for Neatpad.
  - CI builds it too: `build.yml`'s `macos` job (macos-15, Homebrew's GTK), which checks the bundle and runs
    the core tests; the GTK tests need a desktop session.
  - Not yet: the GTK Inspector freezes there.
- **Next:** Perhaps a COPR spec for Fedora, from the same install rules.

## Open decisions

| Decision | Needed by | Suggestion |
| --- | --- | --- |
| C++ namespace | Any time; a separate mechanical commit | `neatpad`, with library targets named after their folders |
| Pango spike | Before step 3 if it should shape `TextLayout` | Do it, timeboxed |
| ANSI code pages on Linux (`Unicode.c`) | Step 5 | glibc `iconv`: part of the C library, so no new dependency |
| Oldest GTK4 and libadwaita versions | Step 8 | Whatever the oldest distro you support ships; CI builds against that |
| How the GTK app ships | Step 9 | Leaning to Flatpak on Flathub, with host file access, for every distro; COPR perhaps for Fedora. AppImage and Snap were turned down |
| Where Linux settings are stored | Step 9 | Decided: `GKeyFile` in `~/.config/catch22/neatpad` (part of GLib, nothing to install) |

## Details to settle during the refactor

- **The filter's temp file** is a Win32 `HANDLE` (`m_hFilterFile`). Move it into TextDocument or `SaveFile` with portable code, rather than adding it to the host.
- **The context menu** (`CreateContextMenu`, an `HMENU`) belongs to the platform class. The engine should only report which commands are available.
- **Fonts:** `LOGFONT`-based settings need a `PangoFontDescription` equivalent. Layouts refer to fonts by index, as `ATTR.font` does today.
- **`Unicode.c`:** the ANSI code page and invariant case comparison are Windows-only and need a POSIX fallback.
- **Large files:** never lay out more than the visible lines, and keep the `LINE_LAYOUT_LIMIT` cap.
- **GTK host:** text input goes through `GtkIMContext`, including preedit (Win32 gets input methods for free through `WM_CHAR`). Host metrics are in logical pixels for HiDPI. Touchpad smooth scrolling has to fit the engine's line-based scroll model.
