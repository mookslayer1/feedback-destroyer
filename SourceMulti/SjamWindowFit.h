#pragma once
/*  SJAM Audio: make plugin windows open where you can see them.

    Two problems on a laptop screen:
      1. The editor's default size can be taller than the screen once the menu bar and the
         host's own title bar are counted, so the bottom hangs off.
      2. Some hosts (SuperRack) put the new window's TOP-LEFT corner near the middle of the
         screen, so a big plugin hangs off the right and bottom.

    sjam::fitWidthToScreen() picks an opening width that fits the main screen (keeping the
    editor's shape). sjam::WindowFitter, once the editor is on screen, checks whether any of
    it hangs off the screen and, if so, centres the host's window. It only moves a window
    that is roughly the plugin's own size (a plugin window, not a host's main window with the
    plugin docked inside it), and only once, when the editor opens.                          */

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_MAC
 #include <objc/objc.h>
 #include <objc/message.h>
 #include <objc/runtime.h>
#endif

namespace sjam
{
    /** The widest editor (keeping baseW : baseH) that fits the main screen's usable area,
        leaving room for a host title bar, but no wider than `wantedW`, clamped to the limits. */
    inline int fitWidthToScreen (int baseW, int baseH, int wantedW, int minW, int maxW)
    {
        int w = wantedW;
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        {
            const auto a = d->userArea;   // the screen minus the menu bar and the Dock
            const double s = juce::jmin ((a.getWidth() - 24) / (double) baseW,
                                         (a.getHeight() - 48) / (double) baseH);
            if (s > 0.2) w = juce::jmin (w, (int) (baseW * s));
        }
        return juce::jlimit (minW, juce::jmax (minW, maxW), w);
    }

    /** Attach in the editor's constructor: windowFitter.attachTo (*this); */
    class WindowFitter : private juce::Timer
    {
    public:
        void attachTo (juce::Component& c) { comp = &c; tries = 0; startTimer (200); }
        ~WindowFitter() override { stopTimer(); }

    private:
       #if JUCE_MAC
        struct Rect { double x, y, w, h; };   // same layout as NSRect (CGFloat = double on 64-bit)

        static Rect frameOf (id obj)
        {
            const SEL s = sel_registerName ("frame");
           #if defined (__x86_64__)
            Rect r;   // big structs come back through a hidden pointer on Intel
            ((void (*) (Rect*, id, SEL)) objc_msgSend_stret) (&r, obj, s);
            return r;
           #else
            return ((Rect (*) (id, SEL)) objc_msgSend) (obj, s);
           #endif
        }
       #endif

        void timerCallback() override
        {
            if (comp == nullptr) { stopTimer(); return; }
            auto* peer = comp->getPeer();
            if (! comp->isShowing() || peer == nullptr)
            {
                if (++tries > 50) stopTimer();   // give up after ~10 s
                return;
            }
            if (++tries < 2) return;             // let the host finish placing its window
            stopTimer();

            const auto bounds = comp->getScreenBounds();
            const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (bounds);
            if (display == nullptr || display->userArea.contains (bounds))
                return;                          // already fully on screen: leave it where the host put it

           #if JUCE_MAC
            if (auto view = (id) peer->getNativeHandle())
            {
                const id window = ((id (*) (id, SEL)) objc_msgSend) (view, sel_registerName ("window"));
                if (window == nullptr) return;

                // only move a window that is about the plugin's own size (plus a host title bar
                // or toolbar), never a host's big main window with the plugin docked inside it
                const auto f = frameOf (window);
                if (f.w > bounds.getWidth() + 420 || f.h > bounds.getHeight() + 220)
                    return;

                ((void (*) (id, SEL)) objc_msgSend) (window, sel_registerName ("center"));
            }
           #endif
        }

        juce::Component::SafePointer<juce::Component> comp;
        int tries = 0;
    };
}
