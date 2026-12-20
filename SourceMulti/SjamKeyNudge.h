#pragma once

// =============================================================================
//  SJAM Audio - arrow-key nudging, shared by every plugin in the range.
//
//  Click any knob, slider or graph handle, then:
//      Up / Down            move it 1% of its travel per press (hold to keep going)
//      Shift + Up / Down    fine: 0.1% per press
//      Cmd (Ctrl) + Up/Down coarse: 10% per press
//      Esc                  let go of the control
//
//  Stepped controls always move at least one step. A run of presses counts as
//  one automation gesture, so the DAW records it like a single knob move.
//
//  Hook-up, in the editor:
//      #include "SjamKeyNudge.h"
//      sjam::KeyNudge keyNudge;          // declare it LAST among the members
//      keyNudge.attachTo (*this);        // at the end of the constructor
//
//  Every juce::Slider in the editor works straight away. Custom controls (graph
//  handles, notches) join in by also deriving from sjam::KeyNudgeTarget.
// =============================================================================

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace sjam
{
    // A component with movable values that isn't a juce::Slider (graph handles etc).
    struct KeyNudgeTarget
    {
        virtual ~KeyNudgeTarget() = default;

        // The parameter for the handle that was clicked last, or nullptr if none.
        virtual juce::RangedAudioParameter* getNudgeParameter() { return nullptr; }

        // Optional: keep a nudged value legal (e.g. LO below HI). Plain units.
        virtual float constrainNudge (juce::RangedAudioParameter&, float newValue) { return newValue; }

        // For values that aren't host parameters. direction is +1 (up) or -1 (down).
        // Return true if something moved.
        virtual bool nudgeValue (int /*direction*/, juce::ModifierKeys) { return false; }
    };

    class KeyNudge : private juce::MouseListener,
                     private juce::KeyListener,
                     private juce::ComponentListener,
                     private juce::Timer
    {
    public:
        KeyNudge() = default;
        ~KeyNudge() override { detach(); }

        void attachTo (juce::Component& editorToWatch)
        {
            detach();
            editor = &editorToWatch;
            editor->setWantsKeyboardFocus (true);
            editor->addMouseListener (this, true);   // sees clicks on every child
            editor->addKeyListener (this);           // keys bubble up to the editor
        }

        void detach()
        {
            clearSelection();
            if (auto* e = editor.getComponent())
            {
                e->removeMouseListener (this);
                e->removeKeyListener (this);
            }
            editor = nullptr;
        }

        // Fraction of a control's travel per key press.
        static double stepFor (juce::ModifierKeys m)
        {
            if (m.isShiftDown())                        return 0.001;
            if (m.isCommandDown() || m.isCtrlDown())    return 0.1;
            return 0.01;
        }

    private:
        //======================================================================
        // Highlight drawn over the selected slider, so you can see what the arrows move.
        struct Ring : public juce::Component
        {
            explicit Ring (juce::Colour c) : colour (c) { setInterceptsMouseClicks (false, false); }

            void paint (juce::Graphics& g) override
            {
                g.setColour (colour.withAlpha (0.75f));
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f, 1.3f);
            }

            juce::Colour colour;
        };

        //======================================================================
        void mouseDown (const juce::MouseEvent& e) override
        {
            auto* clicked = e.originalComponent;

            // Typing a value into a knob's text box: leave the keyboard alone.
            if (dynamic_cast<juce::TextEditor*> (clicked) != nullptr)
                return;

            juce::Slider* newSlider = nullptr;
            juce::Component* newTarget = nullptr;

            for (auto* c = clicked; c != nullptr; c = c->getParentComponent())
            {
                if (dynamic_cast<juce::Button*> (c) != nullptr
                     || dynamic_cast<juce::ComboBox*> (c) != nullptr) break;   // buttons and menus keep their own keys
                if (auto* s = dynamic_cast<juce::Slider*> (c))      { newSlider = s; break; }
                if (dynamic_cast<KeyNudgeTarget*> (c) != nullptr)   { newTarget = c; break; }
                if (c == editor.getComponent()) break;
            }

            if (newSlider != slider.getComponent() || newTarget != target.getComponent())
                clearSelection();

            if (newSlider != nullptr)       selectSlider (*newSlider);
            else if (newTarget != nullptr)  target = newTarget;
            else                            return;      // clicked a button, combo, empty space...

            if (auto* ed = editor.getComponent())
                if (ed->isShowing())
                    ed->grabKeyboardFocus();
        }

        //======================================================================
        bool keyPressed (const juce::KeyPress& key, juce::Component*) override
        {
            const int code = key.getKeyCode();

            if (code == juce::KeyPress::escapeKey && hasSelection())
            {
                clearSelection();
                return true;
            }

            if (code != juce::KeyPress::upKey && code != juce::KeyPress::downKey)
                return false;                           // let the host have everything else

            const int dir = code == juce::KeyPress::upKey ? 1 : -1;
            const auto mods = key.getModifiers();

            if (auto* s = slider.getComponent())
                return nudgeSlider (*s, dir, mods);

            if (auto* c = target.getComponent())
                if (auto* t = dynamic_cast<KeyNudgeTarget*> (c))
                {
                    if (auto* p = t->getNudgeParameter())
                    {
                        nudgeParameter (*p, *t, dir, mods);
                        c->repaint();
                        return true;
                    }

                    if (t->nudgeValue (dir, mods))
                    {
                        c->repaint();
                        return true;
                    }
                }

            return false;
        }

        bool nudgeSlider (juce::Slider& s, int dir, juce::ModifierKeys mods)
        {
            if (! s.isEnabled() || s.isTwoValue() || s.isThreeValue())
                return false;

            const double current = s.getValue();
            const double prop = juce::jlimit (0.0, 1.0, s.valueToProportionOfLength (current) + dir * stepFor (mods));
            double next = s.proportionOfLengthToValue (prop);

            const double interval = s.getInterval();
            if (interval > 0.0)
            {
                const double start = s.getMinimum();
                next = start + interval * std::round ((next - start) / interval);
                if (std::abs (next - current) < interval * 0.5)        // too small to reach the next step
                    next = current + dir * interval;
            }

            next = juce::jlimit (s.getMinimum(), s.getMaximum(), next);

            if (sliderGesture == nullptr)
                sliderGesture = std::make_unique<juce::Slider::ScopedDragNotification> (s);
            startTimer (gestureHoldMs);

            s.setValue (next, juce::sendNotificationSync);
            return true;                                // consume the key even at the end stop
        }

        void nudgeParameter (juce::RangedAudioParameter& p, KeyNudgeTarget& t, int dir, juce::ModifierKeys mods)
        {
            const auto& range = p.getNormalisableRange();
            const float currentNorm = p.getValue();
            const float current = range.convertFrom0to1 (currentNorm);

            const float norm = juce::jlimit (0.0f, 1.0f, currentNorm + (float) (dir * stepFor (mods)));
            float next = range.snapToLegalValue (range.convertFrom0to1 (norm));

            if (range.interval > 0.0f && std::abs (next - current) < range.interval * 0.5f)
                next = range.snapToLegalValue (current + (float) dir * range.interval);

            next = range.snapToLegalValue (t.constrainNudge (p, next));

            if (gestureParam != &p)
            {
                endGesture();
                gestureParam = &p;
                p.beginChangeGesture();
            }
            startTimer (gestureHoldMs);

            p.setValueNotifyingHost (range.convertTo0to1 (next));
        }

        //======================================================================
        void selectSlider (juce::Slider& s)
        {
            if (slider.getComponent() == &s)
                return;

            slider = &s;
            const auto colour = s.isRotary() ? s.findColour (juce::Slider::rotarySliderFillColourId)
                                             : s.findColour (juce::Slider::thumbColourId);
            ring = std::make_unique<Ring> (colour);
            s.addAndMakeVisible (*ring);
            ring->setBounds (s.getLocalBounds());
            s.addComponentListener (this);
        }

        void componentMovedOrResized (juce::Component& c, bool, bool) override
        {
            if (ring != nullptr && &c == slider.getComponent())
                ring->setBounds (c.getLocalBounds());
        }

        bool hasSelection() const { return slider != nullptr || target != nullptr; }

        void clearSelection()
        {
            endGesture();

            if (auto* s = slider.getComponent())
            {
                s->removeComponentListener (this);
                if (ring != nullptr) s->removeChildComponent (ring.get());
            }

            ring.reset();
            slider = nullptr;
            target = nullptr;
        }

        // A run of key presses is one gesture; it ends once the keys go quiet.
        void timerCallback() override { endGesture(); }

        void endGesture()
        {
            stopTimer();

            if (sliderGesture != nullptr)
            {
                if (slider.getComponent() != nullptr)
                    sliderGesture.reset();
                else
                    (void) sliderGesture.release();    // slider already gone: nothing left to notify
            }

            if (gestureParam != nullptr)
            {
                gestureParam->endChangeGesture();
                gestureParam = nullptr;
            }
        }

        static constexpr int gestureHoldMs = 600;

        juce::Component::SafePointer<juce::Component> editor;
        juce::Component::SafePointer<juce::Slider> slider;
        juce::Component::SafePointer<juce::Component> target;
        std::unique_ptr<Ring> ring;
        std::unique_ptr<juce::Slider::ScopedDragNotification> sliderGesture;
        juce::RangedAudioParameter* gestureParam = nullptr;

        JUCE_DECLARE_NON_COPYABLE (KeyNudge)
    };
}
