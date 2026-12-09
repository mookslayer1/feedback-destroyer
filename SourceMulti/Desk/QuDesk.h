#pragma once
//==============================================================================
//  Freq'd Out - Qu desk link                                     SJAM Audio
//
//  Talks to an Allen & Heath Qu mixer over its USB MIDI port (Qu MIDI Protocol
//  V1.9+): sets GEQ bands on Main LR or a mix, switches the GEQ in, mutes mix
//  masters for the sequential mode, and tries to read the GEQ back first so
//  "Undo desk" can put back exactly what was there (e.g. a room curve).
//
//  The audio thread never touches MIDI: it posts small commands into a
//  lock-free queue and a background thread does the sending.
//
//  NRPN:  BN 63 CH, BN 62 ID, BN 06 VA, BN 26 VX     (N = Qu MIDI channel - 1)
//    GEQ gain   ID 70, VA 00..7F = -12..+12 dB, VX = band 00..1B (31.5 Hz..16 kHz)
//    GEQ in/out ID 71, VA 01 = in, VX 00
//  Mute:  9N CH 7F 9N CH 00 (on)   9N CH 3F 9N CH 00 (off)
//  Channels: Mix 1-4 = 60-63, Mix 5-6 / 7-8 / 9-10 = 64-66, Main LR = 67
//==============================================================================

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include "../Capture/CaptureRecorder.h"   // SpscRing

namespace sjam
{

class QuDesk : private juce::Thread,
               private juce::MidiInputCallback
{
public:
    static constexpr int kBands = 28;
    static constexpr int kTargets = 8;
    static constexpr int kMidiChannel = 1;          // the Qu's MIDI channel (not the DAW Control one)
    static constexpr float kRangeDb = 12.f;

    static double bandHz (int b)
    {
        static const double hz[kBands] = { 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
                                           800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000,
                                           10000, 12500, 16000 };
        return hz[juce::jlimit (0, kBands - 1, b)];
    }

    static int targetChannel (int t)
    {
        static const int ch[kTargets] = { 0x67, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66 };
        return ch[juce::jlimit (0, kTargets - 1, t)];
    }

    static const char* targetName (int t)
    {
        static const char* n[kTargets] = { "Main LR", "Mix 1", "Mix 2", "Mix 3", "Mix 4", "Mix 5-6", "Mix 7-8", "Mix 9-10" };
        return n[juce::jlimit (0, kTargets - 1, t)];
    }

    // Nearest GEQ band, and how far away it is in octaves.
    static int nearestBand (double hz, double& octaves)
    {
        int best = 0;
        double bestD = 1e9;
        for (int b = 0; b < kBands; ++b)
        {
            const double d = std::abs (std::log2 (hz / bandHz (b)));
            if (d < bestD) { bestD = d; best = b; }
        }
        octaves = bestD;
        return best;
    }

    enum Kind { SetCut = 1, ReadBase = 2, Undo = 3, Mute = 4 };
    struct Cmd { int kind = 0, target = 0, band = 0; float value = 0.f; };

    enum Link { NotWanted = 0, Searching = 1, Connected = 2 };
    enum Base { BaseUnknown = 0, BaseReading = 1, BaseRead = 2, BaseAssumedFlat = 3, BasePartial = 4 };

    QuDesk() : juce::Thread ("Freqd Out desk link")
    {
        queue.allocate (512);
        for (auto& t : cut) for (auto& c : t) c.store (0.f);
        for (auto& t : base) for (auto& c : t) c.store (0.f);
        for (auto& t : seen) for (auto& c : t) c.store (-100.f);
        for (auto& s : baseState) s.store (BaseUnknown);
        for (auto& t : known) for (auto& k : t) k.store (false);
    }

    ~QuDesk() override { shutdown(); }

    // Message thread (prepareToPlay). Cheap: the thread sleeps until the link is wanted.
    void launch()
    {
        if (! isThreadRunning())
            startThread (juce::Thread::Priority::low);
    }

    void shutdown()
    {
        stopThread (2000);
        closePorts();
    }

    // Audio thread: say whether the desk is needed (desk-first or sequence switched on).
    void setWanted (bool w) noexcept { wanted.store (w); }

    // Audio thread: queue a command. Never blocks.
    bool post (int kind, int target, int band = 0, float value = 0.f) noexcept
    {
        return queue.push ({ kind, target, band, value });
    }

    // Any thread
    int link() const noexcept { return linkState.load(); }
    bool connected() const noexcept { return linkState.load() == Connected; }
    int baseStatus (int t) const noexcept { return baseState[(size_t) juce::jlimit (0, kTargets - 1, t)].load(); }
    float cutDb (int t, int b) const noexcept { return cut[(size_t) t][(size_t) b].load(); }
    float baseDb (int t, int b) const noexcept { return base[(size_t) t][(size_t) b].load(); }
    // True once this band's own setting has been read from the desk, so changing it can be undone exactly.
    bool bandKnown (int t, int b) const noexcept { return known[(size_t) t][(size_t) b].load(); }
    juce::String portName() const { const juce::ScopedLock sl (nameLock); return name; }

private:
    //--------------------------------------------------------------------------
    void run() override
    {
        double nextTry = 0;

        while (! threadShouldExit())
        {
            if (! wanted.load())
            {
                if (out != nullptr) closePorts();
                linkState.store (NotWanted);
                drainQueue (false);
                wait (100);
                continue;
            }

            if (out == nullptr)
            {
                linkState.store (Searching);
                const double now = juce::Time::getMillisecondCounterHiRes();
                if (now >= nextTry)
                {
                    openPorts();
                    nextTry = now + 2000.0;
                }
                if (out == nullptr) { wait (50); continue; }
                linkState.store (Connected);
            }

            drainQueue (true);
            wait (5);
        }
    }

    void drainQueue (bool act)
    {
        Cmd c;
        while (queue.pop (&c, 1) == 1)
        {
            if (! act || out == nullptr) continue;
            switch (c.kind)
            {
                case SetCut:   doSetCut (c.target, c.band, c.value); break;
                case ReadBase: doReadBase (c.target); break;
                case Undo:     doUndo (c.target); break;
                case Mute:     doMute (c.target, c.value > 0.5f); break;
                default: break;
            }
        }
    }

    //--------------------------------------------------------------------------
    void openPorts()
    {
        for (auto& d : juce::MidiOutput::getAvailableDevices())
        {
            if (d.name.containsIgnoreCase ("Qu"))
            {
                out = juce::MidiOutput::openDevice (d.identifier);
                if (out != nullptr)
                {
                    const juce::ScopedLock sl (nameLock);
                    name = d.name;
                    break;
                }
            }
        }

        if (out == nullptr) return;

        for (auto& d : juce::MidiInput::getAvailableDevices())
        {
            if (d.name.containsIgnoreCase ("Qu"))
            {
                in = juce::MidiInput::openDevice (d.identifier, this);
                if (in != nullptr) { in->start(); break; }
            }
        }
    }

    void closePorts()
    {
        if (in != nullptr) { in->stop(); in.reset(); }
        out.reset();
        geqInSent.fill (false);
    }

    //--------------------------------------------------------------------------
    void nrpn (int ch, int id, int value, int index)
    {
        const int mc = kMidiChannel;
        out->sendMessageNow (juce::MidiMessage::controllerEvent (mc, 0x63, ch));
        out->sendMessageNow (juce::MidiMessage::controllerEvent (mc, 0x62, id));
        out->sendMessageNow (juce::MidiMessage::controllerEvent (mc, 0x06, juce::jlimit (0, 127, value)));
        out->sendMessageNow (juce::MidiMessage::controllerEvent (mc, 0x26, index));
        juce::Thread::sleep (4);
    }

    static int dbToValue (float db)
    {
        db = juce::jlimit (-kRangeDb, kRangeDb, db);
        return juce::roundToInt ((db + kRangeDb) / (2.f * kRangeDb) * 127.f);
    }

    static float valueToDb (int v) { return (float) v / 127.f * 2.f * kRangeDb - kRangeDb; }

    void doSetCut (int t, int b, float cutDb)
    {
        if (t < 0 || t >= kTargets || b < 0 || b >= kBands) return;
        if (! known[(size_t) t][(size_t) b].load())
            return;                  // never overwrite a setting we haven't read

        cut[(size_t) t][(size_t) b].store (juce::jmax (0.f, cutDb));
        nrpn (targetChannel (t), 0x70, dbToValue (base[(size_t) t][(size_t) b].load() - cutDb), b);

        if (! geqInSent[(size_t) t])
        {
            nrpn (targetChannel (t), 0x71, 0x01, 0x00);
            geqInSent[(size_t) t] = true;
        }
    }

    // Ask the desk for its state and keep what it says about this target's GEQ.
    // Only when Freq'd Out hasn't changed that GEQ yet, so the saved values are really yours.
    void doReadBase (int t)
    {
        if (t < 0 || t >= kTargets) return;
        for (int b = 0; b < kBands; ++b)
            if (cut[(size_t) t][(size_t) b].load() > 0.f)
                return;

        baseState[(size_t) t].store (BaseReading);
        for (auto& s : seen[(size_t) t]) s.store (-100.f);

        // Qu "all-call" state request: F0 00 00 1A 50 11 01 00 7F 10 00 F7
        const juce::uint8 req[] = { 0x00, 0x00, 0x1A, 0x50, 0x11, 0x01, 0x00, 0x7F, 0x10, 0x00 };
        out->sendMessageNow (juce::MidiMessage::createSysExMessage (req, (int) sizeof (req)));

        const double until = juce::Time::getMillisecondCounterHiRes() + 3000.0;
        while (juce::Time::getMillisecondCounterHiRes() < until && ! threadShouldExit())
            wait (20);

        int got = 0;
        for (int b = 0; b < kBands; ++b)
        {
            const float v = seen[(size_t) t][(size_t) b].load();
            if (v > -50.f) { base[(size_t) t][(size_t) b].store (v); known[(size_t) t][(size_t) b].store (true); ++got; }
            else { base[(size_t) t][(size_t) b].store (0.f); known[(size_t) t][(size_t) b].store (false); }
        }
        baseState[(size_t) t].store (got == kBands ? BaseRead : got > 0 ? BasePartial : BaseAssumedFlat);
    }

    void doUndo (int t)
    {
        for (int tt = 0; tt < kTargets; ++tt)
        {
            if (t >= 0 && tt != t) continue;
            for (int b = 0; b < kBands; ++b)
            {
                if (cut[(size_t) tt][(size_t) b].load() <= 0.f) continue;
                cut[(size_t) tt][(size_t) b].store (0.f);
                nrpn (targetChannel (tt), 0x70, dbToValue (base[(size_t) tt][(size_t) b].load()), b);
            }
        }
    }

    void doMute (int t, bool on)
    {
        if (t < 0 || t >= kTargets) return;
        const int ch = targetChannel (t);
        out->sendMessageNow (juce::MidiMessage::noteOn (kMidiChannel, ch, (juce::uint8) (on ? 0x7F : 0x3F)));
        out->sendMessageNow (juce::MidiMessage::noteOn (kMidiChannel, ch, (juce::uint8) 0x00));
        juce::Thread::sleep (4);
    }

    //--------------------------------------------------------------------------
    // MIDI input thread: follow NRPN GEQ values the desk sends (state push, or faders moved on the desk).
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
    {
        if (! m.isController() || m.getChannel() != kMidiChannel) return;
        const int cc = m.getControllerNumber(), v = m.getControllerValue();
        if (cc == 0x63) nrpnCh = v;
        else if (cc == 0x62) nrpnId = v;
        else if (cc == 0x06) nrpnVa = v;
        else if (cc == 0x26 && nrpnId == 0x70 && v >= 0 && v < kBands)
        {
            for (int t = 0; t < kTargets; ++t)
                if (targetChannel (t) == nrpnCh)
                    seen[(size_t) t][(size_t) v].store (valueToDb (nrpnVa));
        }
    }

    //--------------------------------------------------------------------------
    SpscRing<Cmd> queue;
    std::atomic<bool> wanted { false };
    std::atomic<int> linkState { NotWanted };
    std::unique_ptr<juce::MidiOutput> out;
    std::unique_ptr<juce::MidiInput> in;
    juce::CriticalSection nameLock;
    juce::String name;
    std::array<bool, kTargets> geqInSent {};

    std::array<std::array<std::atomic<float>, kBands>, kTargets> cut, base, seen;
    std::array<std::array<std::atomic<bool>, kBands>, kTargets> known;
    std::array<std::atomic<int>, kTargets> baseState;
    int nrpnCh = -1, nrpnId = -1, nrpnVa = 64;   // MIDI input thread only
};

} // namespace sjam
