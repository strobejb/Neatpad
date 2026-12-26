// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

#pragma once

#ifndef NEATPAD_TEXTVIEW_GTK_INCLUDED
#define NEATPAD_TEXTVIEW_GTK_INCLUDED

#include <gtk/gtk.h>

#include <map>
#include <string>

#include "../TextPalette.h"
#include "../TextViewHost.h"

// What the clipboard offers beside the text when it's whole lines, which a
// paste puts above the caret's line (TextViewClipboard.cpp)
#define NEATPAD_CLIPBOARD_LINES "application/x-neatpad-lines"

class TextView;

//
//	TextViewGtk - the TextView engine's host on GTK. The NeatpadTextView widget
//	holds it, and it holds the engine: it does what the engine asks of its
//	host, and the widget passes the engine its input and its painting.
//
class TextViewGtk : public TextViewHost
{
  public:
    explicit TextViewGtk(GtkWidget *widget);
    ~TextViewGtk() override;

    TextView *View() const;

    // The fonts the view's layouts are in, and its character width
    PangoContext         *Context() const;
    PangoFontDescription *Font() const;
    int                   CharWidth() const;

    void SetFont(const char *description);

    // A control character's label, its code in hex, laid out in the font and
    // measured: made once per font, for the layouts to share
    struct ControlLabel
    {
        PangoLayout *layout;
        int          width;     // across the label
        int          baseline;  // from its top
        int          height;
        int          inkTop;    // its digits, from its top
        int          inkHeight;
    };

    const ControlLabel &Control(unsigned char code) const;

    // The background, text and caret colours (0x00BBGGRR) the system colours
    // and the padding take, as the widget's scheme says
    void SetPalette(uint32_t window, uint32_t text, uint32_t caret);
    void PaletteColours(uint32_t *window, uint32_t *text, uint32_t *caret) const;

    // The palette's colours for the window round the text (TextPalette::window)
    std::map<std::string, uint32_t> windowColours;

    // The palette as it was last resolved, every key's colour
    TextPalette palette;

    // Space between the text and the right edge of its area, clear of an
    // overlay scrollbar. There's none at the top, as in GNOME Text Editor, and
    // the selection margin is the space at the left (see MarginImageSize).
    static const int PAD_RIGHT = 12;

    //
    //	From the widget: its text area's size, painting, scrollbars, input state
    //	and the clipboard's text when it has been read. The widget's points are
    //	in its own coordinates; EnginePoint gives the engine's, inside the padding,
    //	and CaretRect the caret's in the widget's, kept inside it.
    //
    void Resize(int width, int height);
    void EnginePoint(double x, double y, int *engineX, int *engineY) const;
    void CaretRect(GdkRectangle *rect) const;
    void Snapshot(GtkSnapshot *snapshot);

    void AttachScrollbars(GtkAdjustment *vertical, GtkAdjustment *horizontal);
    void Scrolled(bool vertical);

    void SetModifiers(GdkModifierType state);
    void SetMousePosition(int x, int y);
    void Paste(const char *text, bool lines);

    //
    //	TextViewHost
    //
    void Invalidate() override;
    void InvalidateRect(int left, int top, int right, int bottom) override;
    void UpdateNow() override;

    void     ScrollPixels(int dx, int dy, int clipLeft, int clipTop, int clipRight, int clipBottom) override;
    void     SetVScroll(uint64_t max, uint64_t pos, uint64_t page) override;
    uint64_t VScrollTrackPos(uint64_t max) override;
    void     SetHScroll(int max, int pos, int page) override;
    int      HScrollTrackPos() override;

    void CreateCaret(int width, int height) override;
    void DestroyCaret() override;
    void ShowCaret() override;
    void HideCaret() override;
    void SetCaretPos(int x, int y) override;

    bool StartTimer(unsigned id, unsigned milliseconds) override;
    void StopTimer(unsigned id) override;

    void     MousePosition(int *x, int *y) override;
    void     CaptureMouse() override;
    void     ReleaseMouse() override;
    unsigned Modifiers() override;
    void     SetCursor(Cursor cursor) override;

    void     ClientSize(int *width, int *height) override;
    bool     HasFocus() override;
    bool     IsActive() override;
    int      CaretWidth() override;
    int      WheelScrollLines() override;
    uint32_t SystemColour(int index) override;

    int         FontCount() override;
    void        GetFontMetrics(int font, FontMetrics *metrics) override;
    int         TextWidth(const tchar_t *text, int length) override;
    bool        MarginImageSize(int *width, int *height) override;
    TextLayout *CreateLayout() override;

    bool ReadClipboard(const std::function<void(const tchar_t *text, size_t length, bool lines)> &use) override;
    bool WriteClipboard(size_t length, const std::function<size_t(tchar_t *buffer)> &fill, bool lines) override;

    intptr_t Notify(unsigned code, void *info) override;

  private:
    struct Timer
    {
        TextViewGtk *host;
        unsigned     id;
    };

    static gboolean OnTimer(gpointer data);
    static gboolean OnBlink(gpointer data);
    static gboolean OnPaintedScroll(gpointer data);
    static gboolean OnScrollPause(gpointer data);

    void Measure();
    void ForgetControls() const;
    void RestartBlink();
    void StopBlink();

    GtkWidget            *m_widget;
    PangoContext         *m_context;
    PangoFontDescription *m_font;
    PangoLayout          *m_measure; // for TextWidth

    mutable ControlLabel m_controls[32]; // made as they're first needed
    FontMetrics           m_metrics;
    TextView             *m_view;

    uint32_t m_windowColour;
    uint32_t m_textColour;
    uint32_t m_caretColour;

    int m_width; // the engine's area, inside the padding
    int m_height;

    // The caret, drawn with the text: hidden while m_caretHidden isn't 0
    bool m_caretCreated;
    int  m_caretHidden;
    int  m_caretX;
    int  m_caretY;
    int  m_caretWidth;
    int  m_caretHeight;

    // It blinks as GNOME's settings say, shown again as it moves, and stops
    // blinking (shown) once the user has done nothing for a while
    bool   m_caretOn;
    guint  m_blinkTimer;
    gint64 m_blinkUntil;

    GtkAdjustment *m_vadjust;
    GtkAdjustment *m_hadjust;
    bool           m_settingScroll; // the view is moving the scrollbars, not the user

    // Scrollbar ranges set while painting wait until the frame is drawn: GTK
    // can't place a scrollbar part way through drawing it
    struct Range
    {
        bool     pending;
        uint64_t max;
        uint64_t pos;
        uint64_t page;
    };

    bool  m_painting;
    Range m_vpending;
    Range m_hpending;
    guint m_scrollIdle;

    // While the user scrolls, the vertical range waits until they pause. Its
    // page is the bytes shown, which change with the top line, and the
    // scrollbar takes the page into the value it gives: set as it's dragged,
    // the two would move each other, and the text jitter
    bool  m_tracking;
    guint m_scrollPause;

    std::map<unsigned, guint> m_timers;

    unsigned    m_modifiers;
    int         m_mouseX;
    int         m_mouseY;
    std::string m_paste;              // the clipboard's text while a paste reads it
    bool        m_pasteLines = false; // and whether it's whole lines
};

// Emit the widget's signal for a TVNOTIFY_* code (NeatpadTextView.cpp)
void NeatpadTextViewNotify(GtkWidget *widget, unsigned code);

// The widget's host, for tests (NeatpadTextView.cpp)
TextViewGtk *NeatpadTextViewHost(GtkWidget *widget);

#endif
