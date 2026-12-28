#pragma once
/*  SJAM Audio: make a fixed-size plugin window scalable, without touching its own code.

    Wrap the real editor in createEditor():

        return new sjam::ScalableEditor (*this, new MyRealEditor (*this));

    The wrapper keeps the real editor at its own design size and draws it scaled to fit the
    wrapper (a transform, so everything inside, clicks and tooltips included, still works). The
    wrapper is resizable (the host's window frame, and a corner grip), keeps the editor's shape,
    and goes down to about a third of its normal size, so a host can show it small inside a rack
    (Stage Perfect does this) and large on a big screen. Nothing inside the editor changes.     */

#include <juce_audio_processors/juce_audio_processors.h>

namespace sjam
{
    class ScalableEditor : public juce::AudioProcessorEditor
    {
    public:
        static constexpr double minScale = 0.33, maxScale = 1.5;

        ScalableEditor (juce::AudioProcessor& p, juce::AudioProcessorEditor* realEditor)
            : juce::AudioProcessorEditor (p), inner (realEditor)
        {
            jassert (inner != nullptr);
            baseW = juce::jmax (1, inner->getWidth());
            baseH = juce::jmax (1, inner->getHeight());

            inner->setResizable (false, false);   // the wrapper does the resizing (an already-resizable editor keeps the size it opened at)
            addAndMakeVisible (*inner);
            inner->setTopLeftPosition (0, 0);

            setResizable (true, true);
            setResizeLimits (juce::roundToInt (baseW * minScale), juce::roundToInt (baseH * minScale),
                             juce::roundToInt (baseW * maxScale), juce::roundToInt (baseH * maxScale));
            getConstrainer()->setFixedAspectRatio ((double) baseW / (double) baseH);
            setSize (baseW, baseH);
        }

        void resized() override
        {
            const float s = (float) getWidth() / (float) baseW;
            inner->setTransform (juce::AffineTransform::scale (s));
        }

        juce::AudioProcessorEditor& getRealEditor() { return *inner; }

    private:
        std::unique_ptr<juce::AudioProcessorEditor> inner;
        int baseW = 1, baseH = 1;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScalableEditor)
    };
}
