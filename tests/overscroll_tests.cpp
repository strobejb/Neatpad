// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	OverScroll tests: the arithmetic along an overlay bar, the thumb's size and
//	place for a position, the position a dragged thumb shows, and what a click
//	pages to
//
#include "tests.h"
#include "../src/Neatpad/win32/chrome/OverScroll.h"

namespace
{
SCROLLINFO info(int nMin, int nMax, UINT nPage, int nPos)
{
    SCROLLINFO si = {sizeof(si), SIF_ALL};

    si.nMin  = nMin;
    si.nMax  = nMax;
    si.nPage = nPage;
    si.nPos  = nPos;
    return si;
}

void overscroll_scrolls_only_past_a_page()
{
    SCROLLINFO fits  = info(0, 9, 10, 0);
    SCROLLINFO more  = info(0, 10, 10, 0);
    SCROLLINFO empty = info(0, 0, 0, 0);

    CHECK(!OverSB_CanScroll(&fits));
    CHECK(OverSB_CanScroll(&more));
    CHECK(!OverSB_CanScroll(&empty));
}

void overscroll_clamps_the_position()
{
    SCROLLINFO si = info(0, 99, 10, 0);

    CHECK(OverSB_ClampPos(&si, -5) == 0);
    CHECK(OverSB_ClampPos(&si, 50) == 50);
    CHECK(OverSB_ClampPos(&si, 90) == 90);
    CHECK(OverSB_ClampPos(&si, 91) == 90);
}

void overscroll_sizes_the_thumb_by_the_page()
{
    SCROLLINFO si = info(0, 99, 25, 0);
    int        start;
    int        size;

    OverSB_ThumbExtent(&si, 0, 400, 24, &start, &size);
    CHECK(start == 0 && size == 100);

    // a small page still has a thumb to grab
    si.nPage = 1;
    OverSB_ThumbExtent(&si, 0, 400, 24, &start, &size);
    CHECK(size == 24);

    // never longer than the bar
    OverSB_ThumbExtent(&si, 0, 10, 24, &start, &size);
    CHECK(start == 0 && size == 10);
}

void overscroll_places_the_thumb_at_the_ends()
{
    SCROLLINFO si = info(0, 99, 25, 0);
    int        start;
    int        size;

    OverSB_ThumbExtent(&si, 75, 400, 24, &start, &size);
    CHECK(start + size == 400);

    OverSB_ThumbExtent(&si, 1000, 400, 24, &start, &size);
    CHECK(start + size == 400);

    OverSB_ThumbExtent(&si, -3, 400, 24, &start, &size);
    CHECK(start == 0);

    // halfway along the positions is halfway along the room
    OverSB_ThumbExtent(&si, 37, 400, 24, &start, &size);
    CHECK(start == 148 || start == 149);
}

void overscroll_takes_the_position_from_a_dragged_thumb()
{
    SCROLLINFO si = info(0, 99, 25, 0);

    CHECK(OverSB_PosFromThumb(&si, 400, 24, 0) == 0);
    CHECK(OverSB_PosFromThumb(&si, 400, 24, -50) == 0);
    CHECK(OverSB_PosFromThumb(&si, 400, 24, 300) == 75);
    CHECK(OverSB_PosFromThumb(&si, 400, 24, 999) == 75);

    // the thumb goes back where it was for every position
    for (int pos = 0; pos <= 75; pos++)
    {
        int start;
        int size;

        OverSB_ThumbExtent(&si, pos, 400, 24, &start, &size);
        CHECK(OverSB_PosFromThumb(&si, 400, 24, start) == pos);
    }
}

void overscroll_keeps_large_ranges()
{
    // the text view's 64-bit positions, scaled to 16 bits
    SCROLLINFO si = info(0, 0x7fff, 40, 0);
    int        start;
    int        size;

    OverSB_ThumbExtent(&si, 0x7fff - 39, 600, 24, &start, &size);
    CHECK(size == 24 && start + size == 600);
    CHECK(OverSB_PosFromThumb(&si, 600, 24, 600 - 24) == 0x7fff - 39);

    // a range starting above zero
    si = info(100, 199, 10, 100);
    CHECK(OverSB_PosFromThumb(&si, 200, 24, 0) == 100);
    CHECK(OverSB_PosFromThumb(&si, 200, 24, 200) == 190);
}

void overscroll_pages_toward_a_click()
{
    SCROLLINFO si = info(0, 99, 25, 50);
    int        start;
    int        size;

    OverSB_ThumbExtent(&si, 50, 400, 24, &start, &size);

    CHECK(OverSB_PageFromPoint(&si, 400, 24, start - 1) == SB_PAGEUP);
    CHECK(OverSB_PageFromPoint(&si, 400, 24, start) == -1);
    CHECK(OverSB_PageFromPoint(&si, 400, 24, start + size - 1) == -1);
    CHECK(OverSB_PageFromPoint(&si, 400, 24, start + size) == SB_PAGEDOWN);
    CHECK(OverSB_PageFromPoint(&si, 400, 24, 0) == SB_PAGEUP);
    CHECK(OverSB_PageFromPoint(&si, 400, 24, 399) == SB_PAGEDOWN);
}

const test_case tests[] =
{
    { "overscroll_scrolls_only_past_a_page", overscroll_scrolls_only_past_a_page },
    { "overscroll_clamps_the_position", overscroll_clamps_the_position },
    { "overscroll_sizes_the_thumb_by_the_page", overscroll_sizes_the_thumb_by_the_page },
    { "overscroll_places_the_thumb_at_the_ends", overscroll_places_the_thumb_at_the_ends },
    { "overscroll_takes_the_position_from_a_dragged_thumb", overscroll_takes_the_position_from_a_dragged_thumb },
    { "overscroll_keeps_large_ranges", overscroll_keeps_large_ranges },
    { "overscroll_pages_toward_a_click", overscroll_pages_toward_a_click },
};
}

const test_group overscroll_tests = { "overscroll", tests, sizeof(tests) / sizeof(tests[0]) };
