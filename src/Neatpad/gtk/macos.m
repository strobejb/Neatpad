// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		macos.m
//
//	PURPOSE:	What Neatpad for GNOME needs of AppKit on macOS, built only there
//
#import <AppKit/AppKit.h>

#include <gdk/macos/gdkmacos.h>

//
//	A popover's window has closed over this one, with the pointer still in it:
//	macOS sends no entered event, as the pointer hasn't come in from outside,
//	so GDK goes on thinking it's over the popover's window and ignores this
//	window's cursors, and the arrow stays (GTK 4.24). Post the entered event
//	GDK posts for a window that appears under the pointer
//	(checkSendEnterNotify, in GdkMacosWindow.c). Not while a mouse button is
//	down, as when a click outside closed the popover: GDK keeps entered events
//	from a window while a click in another holds the pointer, so FALSE says to
//	try again.
//
gboolean macos_pointer_entered(GdkSurface *surface)
{
    NSWindow *window;
    NSView   *view;
    NSInteger tracking = 0;
    NSEvent  *event;

    if (!GDK_IS_MACOS_SURFACE(surface))
        return TRUE;

    if ([NSEvent pressedMouseButtons] != 0)
        return FALSE;

    window = (NSWindow *)gdk_macos_surface_get_native_window(GDK_MACOS_SURFACE(surface));

    if (!window || !NSPointInRect([NSEvent mouseLocation], [window frame]))
        return TRUE;

    // GDK's view has the tracking area its events are for
    view = [window contentView];

    if ([view respondsToSelector:@selector(trackingArea)])
        tracking = (NSInteger)[view performSelector:@selector(trackingArea)];

    event = [NSEvent enterExitEventWithType:NSEventTypeMouseEntered
                                   location:[window mouseLocationOutsideOfEventStream]
                              modifierFlags:0
                                  timestamp:[[NSApp currentEvent] timestamp]
                               windowNumber:[window windowNumber]
                                    context:NULL
                                eventNumber:0
                             trackingNumber:tracking
                                   userData:nil];

    [NSApp postEvent:event atStart:NO];
    return TRUE;
}

//
//	A colour from anywhere on the screen: AppKit's colour sampler, with its
//	loupe (macOS 10.15 on). picked has the colour in sRGB, or ok FALSE if it
//	was cancelled or there's no sampler.
//
typedef void (*MacosColourPicked)(gboolean ok, double red, double green, double blue);

void macos_pick_colour(MacosColourPicked picked)
{
    if (@available(macOS 10.15, *))
    {
        NSColorSampler *sampler = [[NSColorSampler alloc] init];

        [sampler showSamplerWithSelectionHandler:^(NSColor *colour) {
            NSColor *rgb = [colour colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];

            if (rgb)
                picked(TRUE, [rgb redComponent], [rgb greenComponent], [rgb blueComponent]);
            else
                picked(FALSE, 0, 0, 0);

            [sampler release];
        }];
    }
    else
    {
        picked(FALSE, 0, 0, 0);
    }
}
