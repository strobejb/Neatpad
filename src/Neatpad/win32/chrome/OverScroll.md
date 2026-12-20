# OverScroll

Overlay scrollbars for Win32 windows, in the manner of
[Cool Scrollbars](https://www.catch22.net/tuts/win32/custom-scrollbars/): the
Win32 scrollbar API, prefixed `OverSB_`, so a window's scrolling code doesn't
change.

The bars float over the window's content, as Windows 11's and GNOME's do. A bar
is hidden while nothing scrolls. As the content scrolls, a thin rounded thumb
shows, and fades out 1.5 seconds after scrolling stops. With the pointer near
the edge, the bar widens and shows its track. There are no arrows. The bar can
be in any colours, so its track can be the window's own background.

## How it works

Cool Scrollbars drew in the non-client area. OverScroll's bars are small child
windows at the right and bottom edges of the client area. The window gets
`WS_CLIPCHILDREN`, so neither its painting nor `ScrollWindowEx` touches them.
Each bar paints itself, double-buffered, at the window's DPI.

A bar sends its window `WM_VSCROLL` and `WM_HSCROLL`, with `lParam` NULL, as a
window's own bars do: `SB_PAGEUP` and `SB_PAGEDOWN` (a click on the track,
repeated while the button is held), `SB_THUMBTRACK` and `SB_THUMBPOSITION` (the
thumb dragged, or Shift+click on the track to jump there), and `SB_ENDSCROLL`.
`HIWORD(wParam)` holds 16 bits of the position: read the rest with
`OverSB_GetScrollInfo` and `SIF_TRACKPOS`, as with Win32's bars.

## Using it

A window you own is made without `WS_VSCROLL` and `WS_HSCROLL`, and calls
`InitializeOverSB` (in `WM_CREATE`, say). Then it calls `OverSB_SetScrollInfo`
and the rest where it called the Win32 functions.

```c
case WM_CREATE:
    InitializeOverSB(hwnd);
    break;
...
OverSB_SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
```

A common control sets its own scroll info, through Win32's functions, which
OverScroll doesn't patch. For one of those, put it in a parent window of its own
and call `OverSB_AttachControl`. The control is then sized one scrollbar wider
(or taller) than its parent while it has its own bar, so the parent cuts that
bar off. Its scroll info is read after each of its messages. A dragged thumb
scrolls it a line at a time, as a common control reads a thumb's place from its
own bar.

```c
hwndBox  = CreateWindowEx(0, L"MyBox", 0, WS_CHILD | WS_VISIBLE, ...);
hwndTree = CreateWindowEx(0, WC_TREEVIEW, 0, WS_CHILD | WS_VISIBLE | TVS_NOHSCROLL, ..., hwndBox, ...);
OverSB_AttachControl(hwndTree);
```

The parent then gets the control's notifications, and passes them on.

## API

Each of these has the parameters and return value of the Win32 function it's
named for. On a window without overlay bars, each one calls that function.

| Function | Win32 |
| --- | --- |
| `int OverSB_SetScrollInfo(HWND, int nBar, LPCSCROLLINFO, BOOL fRedraw)` | `SetScrollInfo` |
| `BOOL OverSB_GetScrollInfo(HWND, int nBar, LPSCROLLINFO)` | `GetScrollInfo`, with `SIF_TRACKPOS` while the thumb is dragged |
| `int OverSB_SetScrollPos(HWND, int nBar, int nPos, BOOL fRedraw)` | `SetScrollPos` |
| `int OverSB_GetScrollPos(HWND, int nBar)` | `GetScrollPos` |
| `BOOL OverSB_SetScrollRange(HWND, int nBar, int nMinPos, int nMaxPos, BOOL fRedraw)` | `SetScrollRange` |
| `BOOL OverSB_GetScrollRange(HWND, int nBar, LPINT, LPINT)` | `GetScrollRange` |
| `BOOL OverSB_ShowScrollBar(HWND, int wBar, BOOL bShow)` | `ShowScrollBar` |
| `BOOL OverSB_EnableScrollBar(HWND, UINT wSBflags, UINT wArrows)` | `EnableScrollBar`: with no arrows, a bar is enabled or not |
| `BOOL OverSB_GetScrollBarInfo(HWND, LONG idObject, PSCROLLBARINFO)` | `GetScrollBarInfo` |

`SIF_DISABLENOSCROLL` keeps a bar that has nothing to scroll: it shows an
empty track as the pointer nears it.

These have no Win32 counterpart:

| Function | What it does |
| --- | --- |
| `BOOL InitializeOverSB(HWND)` | Gives a window you own overlay bars. It removes `WS_VSCROLL` and `WS_HSCROLL` and adds `WS_CLIPCHILDREN`. |
| `BOOL OverSB_AttachControl(HWND)` | Gives a common control overlay bars, mirroring its own (see above). |
| `BOOL UninitializeOverSB(HWND)` | Removes the bars. They go by themselves when the window is destroyed. |
| `BOOL OverSB_SetColors(HWND, const OVERSBCOLORS *)` | The track, the thumb, the thumb under the pointer and the thumb dragged. NULL for the defaults, from the system's window colours. |
| `BOOL OverSB_SetSize(HWND, int nBar, int nIdle, int nHover)` | The bars' widths in logical pixels, thin and wide: 3 and 10 to begin with. `nBar` can be `SB_BOTH`. |
| `BOOL OverSB_SetStyle(HWND, UINT)` | `OSBS_AUTOHIDE` (the default) or `OSBS_ALWAYSSHOW`, which keeps the bars shown at their wide width. |

With Windows' "Always show scrollbars" on (Accessibility, Visual effects), the
bars always show, wide, whatever the style.

The arithmetic along a bar is in functions without a window, for tests and for
custom drawing: `OverSB_CanScroll`, `OverSB_ClampPos`, `OverSB_ThumbExtent`,
`OverSB_PosFromThumb` and `OverSB_PageFromPoint`.

## Custom draw

Each bar sends its window (an attached control's parent) `WM_NOTIFY` with
`NM_CUSTOMDRAW`, `idFrom` `SB_HORZ` or `SB_VERT`, before it paints:
`CDDS_PREPAINT` for the whole bar, and then `CDDS_ITEMPREPAINT` with
`dwItemSpec` `OSBP_THUMB` if the answer was `CDRF_NOTIFYITEMDRAW`. Answer
`CDRF_SKIPDEFAULT` to draw it yourself. `uItemState` has `CDIS_HOT` under the
pointer and `CDIS_SELECTED` while dragged.

## OverScrollDefs.h

`OverScrollDefs.h` leaves features out (`OVERSB_ATTACH`, `OVERSB_CUSTOMDRAW`) and
holds the sizes and times: the widths, how near the pointer wakes a bar, the
thumb's least length, the idle time, the fade, and the paging repeat.

## Not done

- Translucency: a bar is opaque, so a window should leave room for it, as
  Neatpad's text view keeps 12 pixels at its right.
- A UI Automation provider: screen readers don't see the bars, though the keys
  still scroll.
- Patching USER32, as Cool Scrollbars' detours did: an attached control's own
  bars are cut off instead.
