/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Cardbox contributors */
/* USB MIDI host for the app (platform.h's uhost_* calls) over usb_host.c (felucca-bsp, from Melodee): the port is the
 * computer-facing device, or the host of a class-compliant USB-MIDI controller (a keyboard, a pad controller), alone
 * or behind one hub. The FM-1 does not power the port: the controller and the FM-1 sit on a powered hub or a powered
 * OTG adapter. While the port is a host there is no computer: no USB-MIDI to a DAW and no update over USB until the
 * app switches back (the platform starts every run as the device, so the update paths are there at power-on). */
static void uhost_enable(int on) { usb_host_switch(on != 0); }
static int uhost_state(void)
{
    if (!usb_host_active())
        return UHOST_OFF;
    return usb_host_connected() ? UHOST_READY : UHOST_WAITING;
}
static int uhost_computer(void) { return !usb_host_active() && usb.config; }
static const char *uhost_name(void) { return usb_host_name(); }
static int uhost_news(void)                       /* the last thing that happened, once */
{
    switch (usb_host_message()) {
    case UH_MSG_MIDI: return UHOST_NEWS_MIDI;
    case UH_MSG_NOMIDI: return UHOST_NEWS_NOT_MIDI;
    case UH_MSG_LOW: return UHOST_NEWS_LOW_SPEED;
    case UH_MSG_LOST: return UHOST_NEWS_LOST;
    default: return UHOST_NEWS_NONE;
    }
}
