#include "PluginEditor.h"

// ---------------------------------------------------------------------------
// Version shown in the window, taken from the project VERSION in CMakeLists.txt,
// so it can never go out of date (e.g. "1.6.0" is shown as "v1.6").
#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "0.0.0"
#endif
static juce::String sjamVersionText()
{
    auto v = juce::String (JucePlugin_VersionString);
    if (v.retainCharacters (".").length() == 2 && v.endsWith (".0"))
        v = v.dropLastCharacters (2);
    return "v" + v;
}


namespace
{
    const juce::Colour kBackground (0xff1b1d21);
    const juce::Colour kStripFill  (0xff23262b);
    const juce::Colour kGrid       (0xff3a3e45);
    const juce::Colour kLatched    (0xff5aa9ff);
    const juce::Colour kFloating   (0xffe0b050);
    const juce::Colour kOff        (0xff7d8189);
    const juce::Colour kHot        (0xffff5a36);
    constexpr float kDetectionThreshold = 18.f;

    juce::String formatFreq (double f)
    {
        if (f >= 1000.0)
            return juce::String (f / 1000.0, 2) + "k";

        return juce::String ((int) std::round (f));
    }
}

FeedbackDestroyerAudioProcessorEditor::FeedbackDestroyerAudioProcessorEditor (FeedbackDestroyerAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p), presets (p, "Freqd Out Multi")
{
    addAndMakeVisible (presets);
    setSize (760, 690);

    for (auto* button : { &startButton, &resetButton })
    {
        button->setColour (juce::TextButton::buttonColourId, kStripFill);
        button->setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (*button);
    }

    startButton.setColour (juce::TextButton::buttonOnColourId, kLatched);

    lowLimitSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    lowLimitSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 22);
    lowLimitSlider.setTextValueSuffix (" Hz");
    addAndMakeVisible (lowLimitSlider);
    lowLimitAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, "lowLimit", lowLimitSlider);

    safetySlider.setSliderStyle (juce::Slider::LinearHorizontal);
    safetySlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 22);
    safetySlider.setTextValueSuffix (" dB");
    addAndMakeVisible (safetySlider);
    safetyAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.apvts, "safety", safetySlider);

    for (auto* sl : { &pushSlider, &maxCutSlider })
    {
        sl->setSliderStyle (juce::Slider::LinearHorizontal);
        sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 22);
        sl->setTextValueSuffix (" dB");
        addAndMakeVisible (*sl);
    }
    pushAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "push", pushSlider);
    maxCutAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "maxCut", maxCutSlider);

    modeBox.addItemList ({ "Quick", "Standard", "Thorough" }, 1);
    addAndMakeVisible (modeBox);
    modeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        proc.apvts, "mode", modeBox);

    startButton.onClick = [this]
    {
        const int ps = proc.procState.load();
        const bool running = ps == FeedbackDestroyerAudioProcessor::Running
                          || ps == FeedbackDestroyerAudioProcessor::Listening
                          || ps == FeedbackDestroyerAudioProcessor::Measuring
                          || ps == FeedbackDestroyerAudioProcessor::Verifying;
        proc.uiCommand.store (running ? FeedbackDestroyerAudioProcessor::CmdStop
                                      : FeedbackDestroyerAudioProcessor::CmdStart);
    };

    resetButton.onClick   = [this] { proc.uiCommand.store (FeedbackDestroyerAudioProcessor::CmdReset); };

    // ---- desk panel (v7.0)
    for (auto* t : { &deskToggle, &seqToggle })
    {
        t->setColour (juce::ToggleButton::textColourId, juce::Colours::white);
        t->setColour (juce::ToggleButton::tickColourId, kLatched);
        addAndMakeVisible (*t);
    }
    deskAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "deskFirst", deskToggle);
    seqAttach  = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "seqOn", seqToggle);

    for (int t = 0; t < sjam::QuDesk::kTargets; ++t)
        deskTargetBox.addItem (sjam::QuDesk::targetName (t), t + 1);
    addAndMakeVisible (deskTargetBox);
    deskTargetAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "deskTarget", deskTargetBox);

    deskMaxSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    deskMaxSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 22);
    deskMaxSlider.setTextValueSuffix (" dB");
    addAndMakeVisible (deskMaxSlider);
    deskMaxAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "deskMaxCut", deskMaxSlider);

    undoDeskButton.setColour (juce::TextButton::buttonColourId, kStripFill);
    undoDeskButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    undoDeskButton.onClick = [this] { proc.uiCommand.store (FeedbackDestroyerAudioProcessor::CmdUndoDesk); };
    addAndMakeVisible (undoDeskButton);

    static const char* shortNames[] = { "LR", "M1", "M2", "M3", "M4", "5-6", "7-8", "9-10" };
    for (int t = 0; t < sjam::QuDesk::kTargets; ++t)
    {
        auto& b = seqButtons[(size_t) t];
        b.setButtonText (shortNames[t]);
        b.setColour (juce::ToggleButton::textColourId, juce::Colours::white);
        b.setColour (juce::ToggleButton::tickColourId, kFloating);
        addAndMakeVisible (b);
        seqButtonAttach[(size_t) t] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            proc.apvts, "seq" + juce::String (t), b);
    }

    startTimerHz (30);

    keyNudge.attachTo (*this);

    windowFitter.attachTo (*this);
}

FeedbackDestroyerAudioProcessorEditor::~FeedbackDestroyerAudioProcessorEditor()
{
    stopTimer();
}

float FeedbackDestroyerAudioProcessorEditor::xForFreq (double f) const
{
    const double hi = juce::jmax (1000.0, (double) proc.highLimitHz.load());
    f = juce::jlimit (30.0, hi, f);
    return (float) strip.getX() + (float) (std::log (f / 30.0) / std::log (hi / 30.0)) * (float) strip.getWidth();
}

float FeedbackDestroyerAudioProcessorEditor::yForDb (float db) const
{
    return (float) strip.getY() + juce::jlimit (0.f, 24.f, db) / 24.f * (float) strip.getHeight();
}

int FeedbackDestroyerAudioProcessorEditor::nearestNotch (int x) const
{
    int best = -1;
    float bestDist = 14.f;

    for (int i = 0; i < FeedbackDestroyerAudioProcessor::kSlots; ++i)
    {
        if (proc.info[(size_t) i].state.load() == FeedbackDestroyerAudioProcessor::Free)
            continue;

        const float d = std::abs (xForFreq (proc.info[(size_t) i].freq.load()) - (float) x);

        if (d < bestDist)
        {
            bestDist = d;
            best = i;
        }
    }

    return best;
}

void FeedbackDestroyerAudioProcessorEditor::resized()
{
    presets.setBounds (228, 14, 300, 30);   // between the title and the main buttons
    heatStrip = { 56, 58, 650, 36 };
    strip     = { 56, 104, 650, 190 };

    startButton.setBounds (536, 14, 88, 30);
    resetButton.setBounds (632, 14, 74, 30);
    lowLimitSlider.setBounds (150, 478, 360, 24);
    modeBox.setBounds (610, 478, 96, 24);
    safetySlider.setBounds (150, 508, 240, 24);
    pushSlider.setBounds (466, 508, 240, 24);
    maxCutSlider.setBounds (150, 538, 240, 24);

    // desk panel
    deskToggle.setBounds (56, 590, 110, 24);
    deskTargetBox.setBounds (170, 590, 110, 24);
    deskMaxSlider.setBounds (400, 590, 200, 24);
    undoDeskButton.setBounds (612, 588, 94, 28);
    seqToggle.setBounds (56, 620, 100, 24);
    for (int t = 0; t < sjam::QuDesk::kTargets; ++t)
        seqButtons[(size_t) t].setBounds (160 + t * 68, 620, 66, 24);
}

void FeedbackDestroyerAudioProcessorEditor::timerCallback()
{
    const int ps0 = proc.procState.load();
    const bool running = ps0 == FeedbackDestroyerAudioProcessor::Running
                      || ps0 == FeedbackDestroyerAudioProcessor::Listening
                      || ps0 == FeedbackDestroyerAudioProcessor::Measuring
                      || ps0 == FeedbackDestroyerAudioProcessor::Verifying;

    startButton.setButtonText (running ? "STOP" : "START");
    startButton.setToggleState (running, juce::dontSendNotification);

    repaint();
}

void FeedbackDestroyerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBackground);

    g.setColour (juce::Colours::white);
    g.setFont (20.0f);
    g.drawText ("Freqd Out Multi " + sjamVersionText(), 20, 14, 360, 28, juce::Justification::centredLeft);

    g.setColour (kStripFill);
    g.fillRect (heatStrip);

    const float bw = (float) heatStrip.getWidth() / (float) FeedbackDestroyerAudioProcessor::kHeatBins;

    for (int b = 0; b < FeedbackDestroyerAudioProcessor::kHeatBins; ++b)
    {
        const float v = proc.heat[(size_t) b].load();
        const float h = juce::jlimit (0.f, 1.f, v / 40.f) * (float) heatStrip.getHeight();

        g.setColour (v >= kDetectionThreshold + 8.f ? kHot
                                                    : (v >= kDetectionThreshold ? kFloating
                                                                                : kLatched.withAlpha (0.6f)));
        g.fillRect ((float) heatStrip.getX() + (float) b * bw,
                    (float) heatStrip.getBottom() - h,
                    juce::jmax (1.f, bw - 1.f),
                    h);
    }

    for (int b = 0; b < FeedbackDestroyerAudioProcessor::kHeatBins; ++b)
    {
        const float x = (float) heatStrip.getX() + (float) b * bw;

        if (proc.roomTone[(size_t) b].load() > 0.5f)
        {
            g.setColour (juce::Colours::grey);
            g.fillRect (x, (float) heatStrip.getBottom() + 2.f, juce::jmax (1.f, bw - 1.f), 3.f);
        }

        const float sv = proc.suspect[(size_t) b].load();

        if (sv > 0.f)
        {
            g.setColour (juce::Colour (0xffff6fb5).withAlpha (0.4f + 0.6f * sv));
            g.fillRect (x, (float) heatStrip.getBottom() + 6.f, juce::jmax (1.f, bw - 1.f), 4.f);
        }
    }

    const float ty = (float) heatStrip.getBottom()
                   - kDetectionThreshold / 40.f * (float) heatStrip.getHeight();
    const float dashes[] = { 4.f, 3.f };

    g.setColour (juce::Colours::white.withAlpha (0.8f));
    g.drawDashedLine (juce::Line<float> ((float) heatStrip.getX(), ty,
                                          (float) heatStrip.getRight(), ty),
                      dashes, 2, 1.f);

    g.setFont (10.0f);
    g.setColour (juce::Colours::grey);
    g.drawText ("Detection", heatStrip.getX() - 54, (int) ty - 6, 50, 12,
                juce::Justification::centredRight);

    g.setColour (kStripFill);
    g.fillRect (strip);

    g.setFont (11.0f);

    for (int db = 0; db <= 24; db += 6)
    {
        const float y = yForDb ((float) db);
        g.setColour (kGrid);
        g.drawHorizontalLine ((int) y, (float) strip.getX(), (float) strip.getRight());
        g.setColour (juce::Colours::grey);
        g.drawText (db == 0 ? "0 dB" : "-" + juce::String (db),
                    8, (int) y - 8, 44, 16, juce::Justification::centredRight);
    }

    const double hi = juce::jmax (1000.0, (double) proc.highLimitHz.load());
    const double marks[] = { 30, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 40000 };

    for (double f : marks)
    {
        if (f > hi)
            break;

        const float x = xForFreq (f);
        g.setColour (kGrid);
        g.drawVerticalLine ((int) x, (float) strip.getY(), (float) strip.getBottom());
        g.setColour (juce::Colours::grey);
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    (int) x - 20, strip.getBottom() + 3, 40, 16, juce::Justification::centred);
    }

    int active = 0;

    for (int i = 0; i < FeedbackDestroyerAudioProcessor::kSlots; ++i)
    {
        const int state = proc.info[(size_t) i].state.load();

        if (state == FeedbackDestroyerAudioProcessor::Free)
            continue;

        ++active;

        const double f  = proc.info[(size_t) i].freq.load();
        const float cut = proc.info[(size_t) i].depth.load();
        const bool latched = state == FeedbackDestroyerAudioProcessor::Latched;
        const bool engaged = proc.info[(size_t) i].engaged.load();
        const bool manual  = proc.info[(size_t) i].manual.load();
        const auto colour = ! engaged ? kOff : (latched ? kLatched : kFloating);

        const float x  = xForFreq (f);
        const float y0 = yForDb (0.f);
        const float y1 = yForDb (cut);

        // Width band: how much of the spectrum this notch covers (f +/- f/2Q on the log axis).
        const double q = juce::jmax (1.0, (double) proc.info[(size_t) i].q.load());
        const float xl = xForFreq (f * (1.0 - 0.5 / q));
        const float xr = xForFreq (f * (1.0 + 0.5 / q));
        const float bandW = juce::jmax (6.f, xr - xl);

        g.setColour (colour.withAlpha (0.14f));
        g.fillRect (x - bandW * 0.5f, y0, bandW, juce::jmax (1.f, y1 - y0));

        g.setColour (colour.withAlpha (0.35f));
        g.fillRect (x - 3.f, y0, 6.f, juce::jmax (1.f, y1 - y0));

        if (bandW > 10.f)
        {
            g.setColour (colour.withAlpha (0.8f));
            g.fillRect (x - bandW * 0.5f, y1 - 1.f, bandW, 2.f);
        }

        g.setColour (colour);
        g.fillRoundedRectangle (x - 8.f, y1 - 3.f, 16.f, 7.f, 2.f);

        if (manual)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (x - 9.f, y1 - 4.f, 18.f, 9.f, 2.f, 1.f);
        }

        if (i == selected)
        {
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.drawVerticalLine ((int) x, (float) strip.getY(), (float) strip.getBottom());
        }

        if (i == hovered || i == selected)
        {
            g.setFont (10.0f);
            g.setColour (colour);
            g.drawText (formatFreq (f), (int) x - 22, (int) y1 + 6, 44, 12,
                        juce::Justification::centred);
        }
    }

    g.setColour (juce::Colours::grey);
    g.setFont (12.0f);
    g.drawText ("Blue: locked   Amber: searching   Grey: off   White outline: manual   Shaded: notch width   |   Hover: frequency   Drag: deeper   Wheel: Q   Double-click: on / off",
                strip.getX(), strip.getBottom() + 22, strip.getWidth(), 16,
                juce::Justification::centredLeft);
    g.drawText ("Under the heat strip:  grey = steady room tone (ignored unless it grows)   pink = band the burst flagged (watched closely)",
                strip.getX(), strip.getBottom() + 40, strip.getWidth(), 16,
                juce::Justification::centredLeft);

    const int ps = proc.procState.load();
    const int secs = (int) proc.elapsedSec.load();

    juce::String status;

    const int pct = (int) std::round (proc.stageProgress.load() * 100.f);

    if (ps == FeedbackDestroyerAudioProcessor::Listening)
        status = "LISTENING  -  learning the room's own tones   " + juce::String (pct) + "%";
    else if (ps == FeedbackDestroyerAudioProcessor::Measuring)
        status = "MEASURING  -  smooth noise burst at " + juce::String (juce::roundToInt (proc.burstLevelUsedDb.load()))
               + " dB, checking where the room rings   " + juce::String (pct) + "%";
    else if (ps == FeedbackDestroyerAudioProcessor::Verifying)
        status = "VERIFYING  -  lifting the gain to check the headroom left   " + juce::String (pct) + "%";
    else if (ps == FeedbackDestroyerAudioProcessor::Running)
        status = "RINGING OUT  -  raise the channel gain as needed   "
               + juce::String (secs / 60) + ":" + juce::String (secs % 60).paddedLeft ('0', 2);
    else if (ps == FeedbackDestroyerAudioProcessor::Done)
    {
        switch (proc.endReason.load())
        {
            case FeedbackDestroyerAudioProcessor::EndCeiling:      status = "COMPLETE  -  gain ceiling reached, notches locked"; break;
            case FeedbackDestroyerAudioProcessor::EndOutOfNotches: status = "STOPPED  -  out of notches, gain pulled back, notches locked"; break;
            case FeedbackDestroyerAudioProcessor::EndTimeLimit:    status = "STOPPED  -  time limit reached, notches locked"; break;
            case FeedbackDestroyerAudioProcessor::EndStopped:      status = "STOPPED  -  notches locked"; break;
            default:                                               status = "COMPLETE  -  notches locked"; break;
        }

        if (proc.tidiedAtEnd.load() > 0)
            status += "  (" + juce::String (proc.tidiedAtEnd.load()) + " overlapping merged)";

        if (proc.verifyResult.load() == 1)
            status = "COMPLETE  -  verified clean at +" + juce::String (juce::roundToInt (proc.verifiedExtraDb.load())) + " dB test gain, notches locked";
        else if (proc.verifyResult.load() == 2)
            status = "LOCKED  -  feedback still appeared at +" + juce::String (juce::roundToInt (proc.verifiedExtraDb.load())) + " dB test gain";

        if (proc.limitedByCut.load())
            status += "  (held back by Max cut)";
    }
    else
        status = "Press START: listen, measure, ring out, verify (running again keeps the existing notches)";

    if (proc.burstResult.load() != 0 || proc.toneCount.load() > 0)
    {
        juce::String sum = "Room tones learned: " + juce::String (proc.toneCount.load());

        if (proc.burstResult.load() == 1)
            sum += "     Estimated margin to feedback: about " + juce::String (juce::roundToInt (proc.loopMarginDb.load()))
                 + " dB     Watched bands: " + juce::String (proc.suspectCount.load());
        else if (proc.burstResult.load() == 2)
            sum += "     Burst could not be heard clearly over the room; ring-out ran without a map";

        g.setColour (juce::Colours::grey);
        g.setFont (12.0f);
        g.drawText (sum, 56, 372, 650, 18, juce::Justification::centredLeft);
    }

    g.setColour (juce::Colours::white);
    g.setFont (16.0f);
    g.drawText (status, 56, 395, 650, 22, juce::Justification::centredLeft);

    g.setFont (13.0f);
    g.setColour (juce::Colours::grey);
    g.drawText ("Low limit", 56, 478, 90, 24, juce::Justification::centredLeft);
    g.drawText ("Stages", 548, 478, 56, 24, juce::Justification::centredLeft);
    g.drawText ("Safety cut", 56, 508, 90, 24, juce::Justification::centredLeft);
    g.drawText ("Test gain", 394, 508, 70, 24, juce::Justification::centredLeft);
    g.drawText ("Max cut", 56, 538, 90, 24, juce::Justification::centredLeft);

    // ---- desk panel (v7.0)
    {
        g.setColour (kGrid);
        g.drawLine (56.f, 572.f, 706.f, 572.f);

        const int link = proc.desk.link();
        juce::String head = "DESK";
        juce::Colour headCol = juce::Colours::grey;
        if (link == sjam::QuDesk::Connected) { head << "  -  " << proc.desk.portName() << " connected"; headCol = kLatched; }
        else if (link == sjam::QuDesk::Searching) { head << "  -  looking for a Qu on USB MIDI..."; headCol = kFloating; }
        else head << "  -  switch on Desk first or Sequence to connect";
        g.setColour (headCol);
        g.setFont (12.0f);
        g.drawText (head, 400, 572, 306, 16, juce::Justification::centredRight);

        g.setColour (juce::Colours::grey);
        g.setFont (13.0f);
        g.drawText ("Max desk cut", 300, 590, 96, 24, juce::Justification::centredLeft);

        const int t = proc.activeTarget.load();
        juce::String line = juce::String (sjam::QuDesk::targetName (t)) + " GEQ:";
        int bands = 0;
        for (int b = 0; b < sjam::QuDesk::kBands; ++b)
        {
            const float c = proc.desk.cutDb (t, b);
            if (c > 0.f)
            {
                line << "  " << formatFreq (sjam::QuDesk::bandHz (b)) << " -" << juce::String ((int) c);
                ++bands;
            }
        }
        if (bands == 0) line << "  no cuts from Freq'd Out";
        line << "     Handed to desk: " << proc.handedToDesk.load() << "   Kept in plugin: " << proc.keptInPlugin.load();
        if (proc.seqLen.load() > 0)
            line << "     Sequence " << (proc.seqPos.load() + 1) << " / " << proc.seqLen.load();

        g.setColour (juce::Colours::white);
        g.setFont (12.0f);
        g.drawText (line, 56, 648, 650, 16, juce::Justification::centredLeft);

        const int bs = proc.desk.baseStatus (t);
        juce::String note;
        if (bs == sjam::QuDesk::BaseReading) note = "Reading the desk's GEQ so Undo can put it back...";
        else if (bs == sjam::QuDesk::BaseRead) note = "Your GEQ settings were read first: Undo desk puts them back exactly.";
        else if (bs == sjam::QuDesk::BasePartial) note = "Only some GEQ bands could be read: the others are left alone (plugin notches there).";
        else if (bs == sjam::QuDesk::BaseAssumedFlat) note = "Couldn't read the desk's GEQ, so desk-first leaves it alone this run (plugin notches only).";
        else note = "Sequence: only the output being rung out is unmuted; all of them are unmuted again at the end.";
        g.setColour (bs == sjam::QuDesk::BaseAssumedFlat ? kFloating : juce::Colours::grey);
        g.drawText (note, 56, 666, 650, 16, juce::Justification::centredLeft);
    }
    g.setColour (juce::Colours::white);
    g.setFont (14.0f);
    double costOct = 0.0;
    for (int i = 0; i < FeedbackDestroyerAudioProcessor::kSlots; ++i)
        if (proc.info[(size_t) i].state.load() != FeedbackDestroyerAudioProcessor::Free && proc.info[(size_t) i].engaged.load())
            costOct += (double) proc.info[(size_t) i].depth.load() * 1.44 / juce::jmax (1.0, (double) proc.info[(size_t) i].q.load());
    const double totalOct = std::log2 (juce::jmax (1000.0, (double) proc.highLimitHz.load()) / 30.0);

    g.drawText ("Gain: " + juce::String (proc.gainDbOut.load(), 1) + " dB     Notches: "
                    + juce::String (active) + " / "
                    + juce::String (FeedbackDestroyerAudioProcessor::kSlots)
                    + "     Tone cost: about " + juce::String (costOct / totalOct, 1) + " dB averaged over the band",
                56, 422, 650, 20, juce::Justification::centredLeft);

    if (selected >= 0 && proc.info[(size_t) selected].state.load()
                           != FeedbackDestroyerAudioProcessor::Free)
    {
        g.drawText ("Selected: " + formatFreq (proc.info[(size_t) selected].freq.load()) + " Hz   cut "
                        + juce::String (proc.info[(size_t) selected].depth.load(), 1) + " dB   Q "
                        + juce::String (proc.info[(size_t) selected].q.load(), 1),
                    56, 448, 650, 20, juce::Justification::centredLeft);
    }
}

void FeedbackDestroyerAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{
    hovered = strip.expanded (0, 20).contains (e.getPosition()) ? nearestNotch (e.x) : -1;
}

void FeedbackDestroyerAudioProcessorEditor::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
}

void FeedbackDestroyerAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    if (strip.expanded (0, 20).contains (e.getPosition()))
        selected = nearestNotch (e.x);
}

void FeedbackDestroyerAudioProcessorEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (selected < 0 || proc.info[(size_t) selected].state.load()
                         == FeedbackDestroyerAudioProcessor::Free)
        return;

    const float depth = (float) (e.y - strip.getY()) / (float) strip.getHeight() * 24.f;
    proc.info[(size_t) selected].manualDepth.store (juce::jlimit (0.5f, 24.f, depth));
}

void FeedbackDestroyerAudioProcessorEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! strip.expanded (0, 20).contains (e.getPosition()))
        return;

    const int i = nearestNotch (e.x);

    if (i >= 0)
        proc.info[(size_t) i].engaged.store (! proc.info[(size_t) i].engaged.load());
}

bool FeedbackDestroyerAudioProcessorEditor::nudgeValue (int direction, juce::ModifierKeys mods)
{
    if (selected < 0 || proc.info[(size_t) selected].state.load()
                         == FeedbackDestroyerAudioProcessor::Free)
        return false;

    auto& slot = proc.info[(size_t) selected];
    const float manual = slot.manualDepth.load();
    const float current = manual > 0.f ? manual : slot.depth.load();
    const float step = mods.isShiftDown() ? 0.1f : (mods.isCommandDown() || mods.isCtrlDown()) ? 3.f : 0.5f;

    // the strip reads downwards (drag down = deeper), so Up means less cut
    slot.manualDepth.store (juce::jlimit (0.5f, 24.f, current - (float) direction * step));
    return true;
}

void FeedbackDestroyerAudioProcessorEditor::mouseWheelMove (const juce::MouseEvent& e,
                                                            const juce::MouseWheelDetails& wheel)
{
    if (! strip.expanded (0, 20).contains (e.getPosition()))
        return;

    const int i = nearestNotch (e.x);

    if (i < 0)
        return;

    selected = i;
    const float q = proc.info[(size_t) i].q.load();
    const float factor = wheel.deltaY > 0.f ? 1.12f : 1.f / 1.12f;
    proc.info[(size_t) i].manualQ.store (juce::jlimit (1.f, 60.f, q * factor));
}
