// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		SidebarIcons.c
//
//	PURPOSE:	The folder panel's icons: one-colour symbolic glyphs, as GNOME's
//				are, drawn from the Segoe Fluent Icons font (Windows 11), or
//				Segoe MDL2 Assets (Windows 10), which have the same codepoints
//				for these. Each is drawn twice: dim, and in the text's colour.
//
#define STRICT

#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <tchar.h>
#include "Neatpad.h"

// the glyphs, in SIDEBAR_ICON_* order
static const WCHAR g_glyphs[SIDEBAR_ICONS] = {
    0xE8B7, // Folder
    0xE838, // FolderOpen
    0xE8A5, // Document
    0xE943, // Code
    0xE91B, // Photo
    0xE974, // ChevronRightMed: bolder and smaller than ChevronRight, as GNOME's
    0xE972, // ChevronDownMed
    0xE712, // More: three dots across, turned upright as GNOME's
};

// the fonts tried, in order
static const TCHAR *g_faces[] = {_T("Segoe Fluent Icons"), _T("Segoe MDL2 Assets")};

// file types shown as code or as pictures
static const TCHAR *g_codeTypes[] = {
    _T(".c"),   _T(".h"),       _T(".cpp"), _T(".hpp"),    _T(".cc"),      _T(".cxx"), _T(".cs"),   _T(".java"),
    _T(".js"),  _T(".ts"),      _T(".mjs"), _T(".rs"),     _T(".py"),      _T(".go"),  _T(".lua"),  _T(".sh"),
    _T(".ps1"), _T(".bat"),     _T(".cmd"), _T(".sql"),    _T(".json"),    _T(".xml"), _T(".html"), _T(".htm"),
    _T(".css"), _T(".yaml"),    _T(".yml"), _T(".toml"),   _T(".ini"),     _T(".asm"), _T(".wat"),  _T(".cmake"),
    _T(".rc"),  _T(".vcxproj"), _T(".sln"), _T(".syntax"), _T(".palette"),
};

static const TCHAR *g_imageTypes[] = {
    _T(".png"), _T(".jpg"), _T(".jpeg"), _T(".gif"), _T(".bmp"),
    _T(".ico"), _T(".svg"), _T(".webp"), _T(".tif"), _T(".tiff"),
};

static BOOL IsType(const TCHAR *ext, const TCHAR **types, int count)
{
    int i;

    for (i = 0; i < count; i++)
    {
        if (lstrcmpi(ext, types[i]) == 0)
            return TRUE;
    }

    return FALSE;
}

//
//	A file's icon, by its type: SIDEBAR_ICON_FILE, _CODE or _IMAGE
//
int SidebarFileIcon(const TCHAR *name)
{
    const TCHAR *ext = PathFindExtension(name);

    if (IsType(ext, g_codeTypes, ARRAYSIZE(g_codeTypes)))
        return SIDEBAR_ICON_CODE;

    if (IsType(ext, g_imageTypes, ARRAYSIZE(g_imageTypes)))
        return SIDEBAR_ICON_IMAGE;

    return SIDEBAR_ICON_FILE;
}

// The first icon font that's installed and has every glyph, size pixels high, or 0
static HFONT IconFont(HDC hdc, int size)
{
    TCHAR face[LF_FACESIZE];
    WORD  indices[SIDEBAR_ICONS];
    int   i;
    int   j;

    for (i = 0; i < ARRAYSIZE(g_faces); i++)
    {
        LOGFONT lf = {0};
        HFONT   hFont;
        HFONT   hOld;
        BOOL    found;

        lf.lfHeight  = -size;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = ANTIALIASED_QUALITY;
        lstrcpyn(lf.lfFaceName, g_faces[i], LF_FACESIZE);

        hFont = CreateFontIndirect(&lf);

        if (hFont == 0)
            continue;

        // the font mapper gives another font for one that isn't there
        hOld  = SelectObject(hdc, hFont);
        found = GetTextFace(hdc, LF_FACESIZE, face) && lstrcmpi(face, g_faces[i]) == 0 &&
                GetGlyphIndicesW(hdc, g_glyphs, SIDEBAR_ICONS, indices, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR;

        for (j = 0; found && j < SIDEBAR_ICONS; j++)
            found = indices[j] != 0xFFFF;

        SelectObject(hdc, hOld);

        if (found)
            return hFont;

        DeleteObject(hFont);
    }

    return 0;
}

//
//	A glyph as a 32-bit bitmap of premultiplied alpha: drawn white on black,
//	in grey anti-aliasing, so each pixel's brightness is how much the glyph
//	covers it, which becomes its alpha in the colour given
//
static HBITMAP GlyphBitmap(HDC hdc, HFONT hFont, WCHAR glyph, int size, COLORREF colour, BOOL upright)
{
    BITMAPINFO bmi  = {0};
    DWORD     *bits = 0;
    HBITMAP    hbm;
    HBITMAP    hOldBitmap;
    HFONT      hOldFont;
    RECT       rect = {0, 0, size, size};
    int        i;

    bmi.bmiHeader.biSize        = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth       = size;
    bmi.bmiHeader.biHeight      = -size;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    hbm = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (void **)&bits, 0, 0);

    if (hbm == 0 || bits == 0)
        return 0;

    ZeroMemory(bits, size * size * sizeof(DWORD));

    hOldBitmap = SelectObject(hdc, hbm);
    hOldFont   = SelectObject(hdc, hFont);

    SetTextColor(hdc, RGB(255, 255, 255));
    SetBkMode(hdc, TRANSPARENT);
    DrawTextW(hdc, &glyph, 1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();

    // turned on its side, by swapping its rows and columns
    for (i = 0; upright && i < size * size; i++)
    {
        int   x = i % size;
        int   y = i / size;
        DWORD swap;

        if (x > y)
        {
            swap              = bits[i];
            bits[i]           = bits[x * size + y];
            bits[x * size + y] = swap;
        }
    }

    for (i = 0; i < size * size; i++)
    {
        DWORD alpha = (bits[i] >> 8) & 0xFF;

        bits[i] = (alpha << 24) | ((GetRValue(colour) * alpha / 255) << 16) | ((GetGValue(colour) * alpha / 255) << 8) |
                  (GetBValue(colour) * alpha / 255);
    }

    SelectObject(hdc, hOldFont);
    SelectObject(hdc, hOldBitmap);
    return hbm;
}

//
//	The panel's icons, size pixels square: SIDEBAR_ICONS of them in the dim
//	colour, then the same in the bright one. 0 if there's no icon font.
//
HIMAGELIST CreateSidebarIcons(int size, COLORREF dim, COLORREF bright)
{
    HDC        hdcScreen = GetDC(0);
    HDC        hdc       = CreateCompatibleDC(hdcScreen);
    HFONT      hFont     = hdc ? IconFont(hdc, size) : 0;
    HIMAGELIST hImages   = 0;
    int        pass;
    int        i;

    ReleaseDC(0, hdcScreen);

    if (hFont)
        hImages = ImageList_Create(size, size, ILC_COLOR32, SIDEBAR_ICONS * 2, 0);

    for (pass = 0; hImages && pass < 2; pass++)
    {
        for (i = 0; i < SIDEBAR_ICONS; i++)
        {
            HBITMAP hbm = GlyphBitmap(hdc, hFont, g_glyphs[i], size, pass ? bright : dim, i == SIDEBAR_ICON_MORE);

            ImageList_Add(hImages, hbm, 0);

            if (hbm)
                DeleteObject(hbm);
        }
    }

    if (hFont)
        DeleteObject(hFont);

    if (hdc)
        DeleteDC(hdc);

    return hImages;
}
