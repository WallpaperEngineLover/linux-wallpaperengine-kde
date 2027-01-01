#pragma once

#include <X11/Xlib.h>
#include <X11/extensions/Xrandr.h>

namespace WallpaperEngine::Render::Drivers {
/** Asks for the events of a monitor that comes, goes or changes its mode; the number they arrive under */
inline int watchScreenChanges (Display* display, const int eventBase) {
    XRRSelectInput (display, DefaultRootWindow (display), RRScreenChangeNotifyMask);

    return eventBase + RRScreenChangeNotify;
}

inline bool takeScreenChanges (Display* display, const int changeEvent) {
    bool any = false;

    for (XEvent event; XCheckTypedEvent (display, changeEvent, &event) == True; any = true) {
	XRRUpdateConfiguration (&event);
    }

    return any;
}

template <typename Visitor>
void forEachConnectedOutput (Display* display, XRRScreenResources* resources, Visitor&& visit) {
    for (int i = 0; i < resources->noutput; i++) {
	XRROutputInfo* info = XRRGetOutputInfo (display, resources, resources->outputs[i]);

	if (info == nullptr) {
	    continue;
	}

	if (info->connection == RR_Connected) {
	    if (XRRCrtcInfo* crtc = XRRGetCrtcInfo (display, resources, info->crtc); crtc != nullptr) {
		visit (*info, *crtc);
		XRRFreeCrtcInfo (crtc);
	    }
	}

	XRRFreeOutputInfo (info);
    }
}
}
