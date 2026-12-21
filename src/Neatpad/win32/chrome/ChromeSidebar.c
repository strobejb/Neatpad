// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		ChromeSidebar.c
//
//	PURPOSE:	The folder panel's tree as GNOME's, its rows drawn here
//				(DrawRow): a rounded fill set in from the panel's edges for
//				the selection and the pointer, then a chevron, the icon and
//				the name, sized in proportion to the font's capital letters
//				as GNOME's are. A row shows a menu button (the selected row's,
//				and the pointer's), which opens the row's menu below it.
//
//				The tree is still the common control, its items and what they
//				do Sidebar.c's: it gives the icons, the font and the colours
//				(ChromeSidebarLayout), and passes on its notifications. The
//				tree lays its rows out by blank images, with room for what's
//				drawn, and has no buttons of its own. Without the chrome it's
//				Explorer's tree, with its own chevrons and highlight.
//
#define STRICT

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <tchar.h>
#include "../Neatpad.h"
#include "Chrome.h"

#if NEATPAD_CHROME && CHROME_SIDEBAR

static HWND              g_hwndChromeTree;
static CHROMESIDEBARMENU g_pfnMenu;

// the panel's icons (Sidebar.c's), its font and colours
static HIMAGELIST g_hIcons;
static HFONT      g_hFont;
static COLORREF   g_rgbPanel;
static COLORREF   g_rgbText;

// Each size is GNOME's in proportion to the font (ChromeSidebarLayout): a
// column for the chevron, a gap, the icon, a gap and the name, which the tree
// leaves room for with blank images (0 while the chrome's not drawing)
static HIMAGELIST g_hBlankIcons;
static int        g_nChevronColumn;
static int        g_nIconGap;
static int        g_nNameGap;
static int        g_nRowInset;  // the fill's margin at each side
static int        g_nRowGap;    // and below it, between rows
static int        g_nRowRadius; // its corners

// The row the pointer's over, which shows its menu button as the selected one
// does, and whether the pointer's over that button, or it's pressed
static HTREEITEM g_hHotRow;
static BOOL      g_fMenuHot;
static BOOL      g_fMenuPressed;
static HTREEITEM g_hMenuRow; // the row whose menu is open, highlighted as the pointer's

// colour a, percent of the way to colour b
static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

// GNOME's px, in proportion to its 16px indent, for an indent of indent px
static int Gnome(int indent, int px)
{
    return (indent * px + 8) / 16;
}

//
//	A row's menu button, as GNOME's: at the right of the row's fill, a 16px
//	icon with 6px each side and 4px above and below, 2px in from its end (of
//	GNOME's 16px indent). FALSE while the chrome's not drawing.
//
static BOOL MenuButtonRect(HTREEITEM item, RECT *rect)
{
    RECT row;
    int  width  = Gnome(g_nChevronColumn, 28);
    int  height = Gnome(g_nChevronColumn, 24);

    if (g_hBlankIcons == 0 || item == 0 || !TreeView_GetItemRect(g_hwndChromeTree, item, &row, FALSE))
        return FALSE;

    row.bottom -= g_nRowGap;

    rect->right  = row.right - g_nRowInset - Gnome(g_nChevronColumn, 2);
    rect->left   = rect->right - width;
    rect->top    = (row.top + row.bottom - height) / 2;
    rect->bottom = rect->top + height;
    return TRUE;
}

// Redraw a row, all of it
static void InvalidateRow(HTREEITEM item)
{
    RECT row;

    if (item && TreeView_GetItemRect(g_hwndChromeTree, item, &row, FALSE))
        InvalidateRect(g_hwndChromeTree, &row, FALSE);
}

// The pointer's row, and whether it's over its menu button: (-1, -1) for none
static void TrackMenuButton(int x, int y)
{
    TVHITTESTINFO ht   = {0};
    HTREEITEM     item = 0;
    RECT          button;
    BOOL          hot = FALSE;

    if (x != -1 || y != -1)
    {
        ht.pt.x = x;
        ht.pt.y = y;
        item    = TreeView_HitTest(g_hwndChromeTree, &ht);
        item    = (ht.flags & (TVHT_ONITEM | TVHT_ONITEMRIGHT | TVHT_ONITEMINDENT)) ? item : 0;
        hot     = item && MenuButtonRect(item, &button) && PtInRect(&button, ht.pt);
    }

    if (item != g_hHotRow || hot != g_fMenuHot)
    {
        InvalidateRow(g_hHotRow);
        InvalidateRow(item);
        g_hHotRow  = item;
        g_fMenuHot = hot;
    }
}

// After a menu: the pointer's row from where it is now, as it may have moved
static void RetrackPointer(void)
{
    TRACKMOUSEEVENT tme = {sizeof(tme)};
    POINT           pt;
    RECT            client;

    GetCursorPos(&pt);
    ScreenToClient(g_hwndChromeTree, &pt);
    GetClientRect(g_hwndChromeTree, &client);

    if (PtInRect(&client, pt))
    {
        tme.dwFlags   = TME_LEAVE;
        tme.hwndTrack = g_hwndChromeTree;
        TrackMouseEvent(&tme);
        TrackMenuButton(pt.x, pt.y);
    }
    else
    {
        TrackMenuButton(-1, -1);
    }
}

//
//	A row, as GNOME's: the selection's or the pointer's fill, a tint of the text
//	over the panel, rounded and set in from its edges, then the chevron (for a
//	folder with anything in it), the icon and the name. The tree draws nothing
//	of it, so none of its theme's fills or focus rectangle.
//
static LRESULT DrawRow(NMTVCUSTOMDRAW *draw)
{
    TVITEMEX item = {0};
    TCHAR    text[MAX_PATH];
    HDC      hdc = draw->nmcd.hdc;
    RECT     row = draw->nmcd.rc;
    RECT     label;
    RECT     body;
    HGDIOBJ  hOldPen;
    HGDIOBJ  hOldFont;
    BOOL     selected;
    BOOL     hot;
    BOOL     menu;
    RECT     button;
    int      image;
    int      cx;
    int      cy;
    int      x;
    int      y;

    switch (draw->nmcd.dwDrawStage)
    {
    case CDDS_PREPAINT:
        return g_hBlankIcons ? CDRF_NOTIFYITEMDRAW : CDRF_DODEFAULT;

    case CDDS_ITEMPREPAINT:
        // the tree asks with an empty rectangle as it measures a row, not to
        // draw it: drawn, its icons would land at the tree's top
        if (IsRectEmpty(&row))
            return CDRF_DODEFAULT;

        item.mask       = TVIF_IMAGE | TVIF_EXPANDEDIMAGE | TVIF_STATE | TVIF_CHILDREN | TVIF_TEXT;
        item.stateMask  = TVIS_EXPANDED | TVIS_SELECTED;
        item.hItem      = (HTREEITEM)draw->nmcd.dwItemSpec;
        item.pszText    = text;
        item.cchTextMax = ARRAYSIZE(text);

        if (!TreeView_GetItem(g_hwndChromeTree, (TVITEM *)&item) ||
            !TreeView_GetItemRect(g_hwndChromeTree, item.hItem, &label, TRUE))
            return CDRF_DODEFAULT;

        selected = (item.state & TVIS_SELECTED) != 0;
        hot      = item.hItem == g_hHotRow;
        menu     = selected || hot || item.hItem == g_hMenuRow;

        // over the menu button only it's highlighted, not the row, but for
        // the row whose menu is open
        if (hot && g_fMenuHot)
            hot = FALSE;

        if (item.hItem == g_hMenuRow)
            hot = TRUE;

        // the panel, then the fill: libadwaita's 10% of the text for the
        // selection, 7% for the pointer, and 13% for both
        SetDCBrushColor(hdc, g_rgbPanel);
        FillRect(hdc, &row, GetStockObject(DC_BRUSH));

        body         = row;
        body.bottom -= g_nRowGap;

        if (selected || hot)
        {
            SetDCBrushColor(hdc, Mix(g_rgbPanel, g_rgbText, selected ? (hot ? 13 : 10) : 7));
            hOldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
            SelectObject(hdc, GetStockObject(DC_BRUSH));
            RoundRect(hdc, body.left + g_nRowInset, body.top, body.right - g_nRowInset + 1, body.bottom + 1,
                      g_nRowRadius * 2, g_nRowRadius * 2);
            SelectObject(hdc, hOldPen);
        }

        image = (item.state & TVIS_EXPANDED) ? item.iExpandedImage : item.iImage;

        // on the selection's or the pointer's fill, in the text's colour, so it
        // stands out from it as the name does
        if ((selected || hot) && image < SIDEBAR_ICONS)
            image += SIDEBAR_ICONS;

        ImageList_GetIconSize(g_hIcons, &cx, &cy);
        x = label.left - g_nNameGap - cx - g_nIconGap - g_nChevronColumn;
        y = (body.top + body.bottom - cy) / 2;

        // the chevron, centred in its column, in the text's colour, as GTK's
        // expander is; none for the open folder, which stays open, as GNOME's
        // header for it has none
        if (item.cChildren && TreeView_GetParent(g_hwndChromeTree, item.hItem) != 0)
            ImageList_Draw(g_hIcons,
                           SIDEBAR_ICONS +
                               ((item.state & TVIS_EXPANDED) ? SIDEBAR_ICON_EXPANDED : SIDEBAR_ICON_COLLAPSED),
                           hdc, x + (g_nChevronColumn - cx) / 2, y, ILD_TRANSPARENT);

        ImageList_Draw(g_hIcons, image, hdc, x + g_nChevronColumn + g_nIconGap, y, ILD_TRANSPARENT);

        // the menu button, on the selected row and the pointer's, with a fill
        // of its own as the pointer's over it (libadwaita's flat button's: 7%
        // of the text, 16% pressed). The name stops short of it where it's
        // shown, and otherwise at the fill's padding.
        MenuButtonRect(item.hItem, &button);

        if (menu && item.hItem == g_hHotRow && (g_fMenuHot || g_fMenuPressed))
        {
            COLORREF under = selected ? Mix(g_rgbPanel, g_rgbText, 10) : g_rgbPanel;

            SetDCBrushColor(hdc, Mix(under, g_rgbText, g_fMenuPressed ? 16 : 7));
            hOldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
            SelectObject(hdc, GetStockObject(DC_BRUSH));
            RoundRect(hdc, button.left, button.top, button.right + 1, button.bottom + 1, g_nRowRadius * 2,
                      g_nRowRadius * 2);
            SelectObject(hdc, hOldPen);
        }

        if (menu)
            ImageList_Draw(g_hIcons, SIDEBAR_ICONS + SIDEBAR_ICON_MORE, hdc, (button.left + button.right - cx) / 2,
                           (button.top + button.bottom - cy) / 2, ILD_TRANSPARENT);

        // the name, in the text's colour whatever the row's state, as GNOME's
        body.left  = label.left;
        body.right = menu ? button.left - g_nIconGap : row.right - g_nRowInset - Gnome(g_nChevronColumn, 8);

        hOldFont = SelectObject(hdc, g_hFont ? g_hFont : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(hdc, g_rgbText);
        SetBkMode(hdc, TRANSPARENT);
        DrawText(hdc, text, -1, &body, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(hdc, hOldFont);
        return CDRF_SKIPDEFAULT;
    }

    return CDRF_DODEFAULT;
}

//
//	The tree: the pointer's row and its menu button, and a click on the button,
//	which shows the row's menu below it, as GTK's popover, and doesn't select
//	the row or open it. Resized, all of it's redrawn: each row is drawn across
//	its width, its fill to the right and its name cut short there, but the tree
//	only redraws what a wider one uncovers.
//
static LRESULT CALLBACK TreeProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    TRACKMOUSEEVENT tme = {sizeof(tme)};
    HTREEITEM       item;
    RECT            button;
    POINT           pt;
    LRESULT         result;

    (void)id;
    (void)data;

    switch (msg)
    {
    case WM_MOUSEMOVE:
        tme.dwFlags   = TME_LEAVE;
        tme.hwndTrack = hwnd;
        TrackMouseEvent(&tme);
        TrackMenuButton(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        break;

    case WM_MOUSELEAVE:
    case WM_MOUSEWHEEL:
    case WM_VSCROLL:
        TrackMenuButton(-1, -1);
        break;

    // the open folder stays open, however it's asked to close (TVE_COLLAPSE,
    // or TVE_TOGGLE, which has its bit)
    case TVM_EXPAND:
        item = (HTREEITEM)lParam;

        if (g_hBlankIcons && (wParam & TVE_COLLAPSE) && item && item == TreeView_GetRoot(hwnd) &&
            (TreeView_GetItemState(hwnd, item, TVIS_EXPANDED) & TVIS_EXPANDED))
            return FALSE;

        break;

    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        pt.x = GET_X_LPARAM(lParam);
        pt.y = GET_Y_LPARAM(lParam);
        TrackMenuButton(pt.x, pt.y);
        item = g_hHotRow;

        if (g_fMenuHot && MenuButtonRect(item, &button))
        {
            g_fMenuPressed = TRUE;
            InvalidateRow(item);

            pt.x = (button.left + button.right) / 2;
            pt.y = button.bottom;
            ClientToScreen(hwnd, &pt);
            g_pfnMenu(item, pt, TPM_CENTERALIGN | TPM_TOPALIGN);

            g_fMenuPressed = FALSE;
            InvalidateRow(g_hHotRow);
            RetrackPointer();
            return 0;
        }

        break;
    }

    result = DefSubclassProc(hwnd, msg, wParam, lParam);

    if (msg == WM_SIZE && g_hBlankIcons)
        InvalidateRect(hwnd, 0, FALSE);

    return result;
}

//
//	count clear images, width by height: the tree's, to lay its rows out by,
//	while the rows are drawn here. They have masks, as the image list takes a
//	32-bit image with no alpha at all as opaque.
//
static HIMAGELIST BlankImages(int width, int height, int count)
{
    HIMAGELIST hBlank = ImageList_Create(width, height, ILC_COLOR32 | ILC_MASK, count, 0);
    HBITMAP    hMask  = CreateBitmap(width, height, 1, 1, 0);
    HDC        hdc    = CreateCompatibleDC(0);
    HGDIOBJ    hOld   = SelectObject(hdc, hMask);
    int        i;

    PatBlt(hdc, 0, 0, width, height, WHITENESS);
    SelectObject(hdc, hOld);
    DeleteDC(hdc);

    for (i = 0; hBlank && i < count; i++)
    {
        HBITMAP hbm = CreateBitmap(width, height, 1, 32, 0);

        ImageList_Add(hBlank, hbm, hMask);
        DeleteObject(hbm);
    }

    DeleteObject(hMask);
    return hBlank;
}

// How high the font's capital letters are, in px: what the eye compares
static int CapHeight(HDC hdc, const TEXTMETRIC *tm)
{
    GLYPHMETRICS gm       = {0};
    MAT2         identity = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};

    // an H's outline, as drawn: OUTLINETEXTMETRIC's otmsCapEmHeight is too
    // small for Segoe UI
    if (GetGlyphOutline(hdc, 'H', GGO_METRICS, &gm, 0, 0, &identity) != GDI_ERROR && gm.gmBlackBoxY > 0)
        return gm.gmBlackBoxY;

    // about 0.7 of the em, for a font that doesn't say
    return (tm->tmHeight - tm->tmInternalLeading) * 7 / 10;
}

// The tree's own chevrons off, as the rows' are drawn here
static void HideTreeButtons(void)
{
    LONG_PTR style = GetWindowLongPtr(g_hwndChromeTree, GWL_STYLE);
    LONG_PTR want  = style & ~(TVS_HASBUTTONS | TVS_LINESATROOT);

    if (want != style)
    {
        SetWindowLongPtr(g_hwndChromeTree, GWL_STYLE, want);
        InvalidateRect(g_hwndChromeTree, 0, TRUE);
    }
}

//
//	Once the tree's made: its rows are drawn here from now on, if the chrome's
//	on. menu shows a row's menu, from its menu button.
//
void ChromeSidebar(HWND hwndTree, CHROMESIDEBARMENU menu)
{
    if (!ChromeEnabled())
        return;

    g_hwndChromeTree = hwndTree;
    g_pfnMenu        = menu;
    SetWindowSubclass(hwndTree, TreeProc, 0, 0);
}

//
//	The tree's layout, for the panel's icons (size px, SIDEBAR_ICONS of them
//	dim then bright), its font and its colours: as GNOME's panel's, by the
//	text's capital letters. FALSE, and nothing changed, without the chrome or
//	the icons: the tree then lays itself out.
//
BOOL ChromeSidebarLayout(HIMAGELIST hIcons, int size, HFONT hFont, COLORREF panel, COLORREF text)
{
    HIMAGELIST hBlank;
    TEXTMETRIC tm = {0};
    HDC        hdc;
    HFONT      hOld;
    int        cap;
    int        indent;
    int        name;
    int        width;

    if (g_hwndChromeTree == 0 || hIcons == 0)
    {
        if (g_hBlankIcons)
            ImageList_Destroy(g_hBlankIcons);

        g_hBlankIcons = 0;
        return FALSE;
    }

    hdc  = GetDC(g_hwndChromeTree);
    hOld = SelectObject(hdc, hFont ? hFont : GetStockObject(DEFAULT_GUI_FONT));
    GetTextMetrics(hdc, &tm);
    cap = CapHeight(hdc, &tm);
    SelectObject(hdc, hOld);
    ReleaseDC(g_hwndChromeTree, hdc);

    // GNOME's panel, by its text's capital letters: a level's indent 1.95
    // times as wide as they're high. As wide is the column for the chevron,
    // and in proportion to it (of GNOME's 16px) 4px to the icon and 6px to
    // the name. A row's fill is 6px in from each side, with 6px corners, 2px
    // above the next, and its content 8px into it.
    indent           = (cap * 195 + 50) / 100;
    g_nChevronColumn = indent;
    g_nIconGap       = Gnome(indent, 4);
    g_nNameGap       = Gnome(indent, 6);
    g_nRowInset      = Gnome(indent, 6);
    g_nRowGap        = Gnome(indent, 2);
    g_nRowRadius     = Gnome(indent, 6);
    name             = g_nRowInset + Gnome(indent, 8) + size + g_nNameGap;

    // where a top-level name starts: the open folder's row has no chevron, so
    // its icon starts at the fill's padding, and each level's chevron is under
    // its parent's icon. Without buttons the tree puts it 6px
    // past its image, and an image wider than the indent a further
    // (width - indent) in.
    width  = (name - 6 + indent + 1) / 2;
    width  = width > indent ? width : name - 6;
    hBlank = BlankImages(width, size, ImageList_GetImageCount(hIcons));

    if (hBlank == 0)
        return ChromeSidebarLayout(0, 0, 0, 0, 0);

    TreeView_SetImageList(g_hwndChromeTree, hBlank, TVSIL_NORMAL);
    HideTreeButtons();

    if (g_hBlankIcons)
        ImageList_Destroy(g_hBlankIcons);

    g_hBlankIcons = hBlank;
    g_hIcons      = hIcons;
    g_hFont       = hFont;
    g_rgbPanel    = panel;
    g_rgbText     = text;

    // GNOME's rows, 3.7 times as high as its capital letters (as its panel
    // measures), and its indent
    TreeView_SetItemHeight(g_hwndChromeTree, (cap * 370 + 50) / 100);
    TreeView_SetIndent(g_hwndChromeTree, indent);
    return TRUE;
}

//
//	The tree's notifications: its rows' custom drawing, and an item going, which
//	mustn't stay the pointer's row
//
LRESULT ChromeSidebarNotify(NMHDR *nmhdr)
{
    if (g_hwndChromeTree == 0 || nmhdr->hwndFrom != g_hwndChromeTree)
        return CDRF_DODEFAULT;

    switch (nmhdr->code)
    {
    case NM_CUSTOMDRAW:
        return DrawRow((NMTVCUSTOMDRAW *)nmhdr);

    case TVN_DELETEITEM:
        if (((NMTREEVIEW *)nmhdr)->itemOld.hItem == g_hHotRow)
        {
            g_hHotRow  = 0;
            g_fMenuHot = FALSE;
        }

        if (((NMTREEVIEW *)nmhdr)->itemOld.hItem == g_hMenuRow)
            g_hMenuRow = 0;

        break;

    // both rows drawn again whole: the menu button moves, and the names end
    // before it or not
    case TVN_SELCHANGED:
        InvalidateRow(((NMTREEVIEW *)nmhdr)->itemOld.hItem);
        InvalidateRow(((NMTREEVIEW *)nmhdr)->itemNew.hItem);
        break;

    // the open folder stays open, as its row has no chevron: Left, or the
    // keyboard's minus, doesn't close it (TRUE)
    case TVN_ITEMEXPANDING:
    {
        NMTREEVIEW *nmtv = (NMTREEVIEW *)nmhdr;

        if (g_hBlankIcons && (nmtv->action & TVE_COLLAPSE) &&
            TreeView_GetParent(g_hwndChromeTree, nmtv->itemNew.hItem) == 0)
            return TRUE;

        break;
    }
    }

    return CDRF_DODEFAULT;
}

//
//	A row's menu's open (item), to say whose it is, highlighted as the
//	pointer's row; or it's closed (0), and the pointer's row is where it is now
//
void ChromeSidebarMenuRow(HTREEITEM item)
{
    if (g_hwndChromeTree == 0)
        return;

    InvalidateRow(g_hMenuRow);
    g_hMenuRow = item;
    InvalidateRow(item);

    if (item == 0)
        RetrackPointer();
}

//
//	The panel's gone
//
void ChromeSidebarDestroy(void)
{
    if (g_hBlankIcons)
        ImageList_Destroy(g_hBlankIcons);

    g_hwndChromeTree = 0;
    g_hBlankIcons    = 0;
    g_hIcons         = 0;
    g_hHotRow        = 0;
    g_hMenuRow       = 0;
    g_fMenuHot       = FALSE;
    g_fMenuPressed   = FALSE;
}

#endif
