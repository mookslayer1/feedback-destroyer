// Stand-alone test for the Capture module / Lab feed (no JUCE needed).
// Simulates a ring-out: room noise, a steady fan-heater tone at 820 Hz,
// two feedback tones that grow until the "detector" notches them, and a
// short vibrato vocal line. Then checks what was written.
//
//   c++ -std=c++17 -O2 -pthread -ISourceMulti tests/capture_test.cpp -o capture_test
//   ./capture_test /tmp/capture_out

#include "Capture/CaptureRecorder.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <random>

int main (int argc, char** argv)
{
    const std::string out = argc > 1 ? argv[1] : "/tmp/capture_out";
    const double sr = 48000.0, pi = 3.14159265358979;

    sjam::CaptureRecorder cap;
    cap.setOutputFolder (out);
    cap.setPluginInfo ("Freqd Out Multi", "6.1");
    cap.prepare (sr);

    std::mt19937 rng (1);
    std::normal_distribution<float> noise (0.f, 0.003f);   // about -50 dBFS room noise

    auto db = [] (double d) { return std::pow (10.0, d / 20.0); };

    double ph1 = 0, ph2 = 0, ph3 = 0, ph4 = 0;
    bool fb1Notched = false, fb2Notched = false, fb2Deepened = false;

    cap.runStarted();

    const int total = (int) (16.0 * sr);
    for (int i = 0; i < total; ++i)
    {
        const double t = i / sr;
        double s = noise (rng);

        // v7.6 close notes: one that turns into the 2500 Hz notch, one never acted on,
        // and one at a pitch already notched (dropped)
        if (i == (int) (4.5 * sr))  cap.notchEvent (sjam::CaptureRecorder::CloseNote, 2502.0, 3.f);
        if (i == (int) (10.0 * sr)) cap.notchEvent (sjam::CaptureRecorder::CloseNote, 4100.0, 4.f);
        if (i == (int) (7.0 * sr))  cap.notchEvent (sjam::CaptureRecorder::CloseNote, 2500.0, 5.f);

        // fan heater: steady, never notched
        s += db (-32) * std::sin (ph1 += 2 * pi * 820 / sr);

        // feedback 1: 2500 Hz from t=3 s, grows 20 dB/s from -70 dB, notched at -20 dB
        if (t > 3.0 && ! fb1Notched)
        {
            const double lv = -70 + 20 * (t - 3.0);
            s += db (lv) * std::sin (ph2 += 2 * pi * 2500 / sr);
            if (lv >= -20) { cap.pushSample ((float) s); cap.notchEvent (sjam::CaptureRecorder::NewNotch, 2500.0, 6.f); fb1Notched = true; continue; }
        }

        // feedback 2: 630 Hz from t=8 s, notched, then rings again and gets deepened
        if (t > 8.0)
        {
            double lv = -70 + 22 * (t - 8.0);
            if (fb2Notched) lv -= 30;
            if (! fb2Deepened || t < 12.0)
                s += db (lv) * std::sin (ph3 += 2 * pi * 630 / sr);
            if (! fb2Notched && lv >= -20) { cap.pushSample ((float) s); cap.notchEvent (sjam::CaptureRecorder::NewNotch, 630.0, 8.f); fb2Notched = true; continue; }
            if (fb2Notched && ! fb2Deepened && lv >= -22) { cap.pushSample ((float) s); cap.notchEvent (sjam::CaptureRecorder::Deepen, 630.0, 8.f); fb2Deepened = true; continue; }
        }

        // vocal-ish line with vibrato around 300 Hz, 12-14 s
        if (t > 12.0 && t < 14.0)
            s += db (-26) * std::sin (ph4 += 2 * pi * (300 + 8 * std::sin (2 * pi * 5.5 * t)) / sr);

        cap.pushSample ((float) s);
    }

    cap.runEnded (1);
    std::this_thread::sleep_for (std::chrono::milliseconds (200));
    std::printf ("examples written: %d, error: %d\n", cap.examplesThisRun(), (int) cap.hadError());

    // v7.6 checks on the Lab events
    std::filesystem::path newest;
    for (auto& d : std::filesystem::directory_iterator (out))
        if (d.is_directory() && (newest.empty() || d.path().filename() > newest.filename())) newest = d.path();
    std::ifstream ev (newest / "events.csv");
    std::string line, all;
    int folded = 0, close = 0, notch2500 = 0;
    while (std::getline (ev, line))
    {
        all += line + "\n";
        if (line.find ("new_notch;obvious=") != std::string::npos && line.find ("2502") != std::string::npos) ++folded;
        if (line.find (",close_note") != std::string::npos) ++close;
        if (line.rfind ("2500.00", 6) != std::string::npos || line.find (",2500.00,") != std::string::npos) ++notch2500;
    }
    std::printf ("%s", all.c_str());
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++fails; };
    check (folded == 1, "a close note followed by a notch becomes one event at the build-up, with obvious=");
    check (close == 1, "a close note never acted on stays a close_note (the one at a notched pitch is dropped)");
    check (notch2500 == 0, "no separate event for the notch that was folded in");
    return fails ? 1 : 0;
}
