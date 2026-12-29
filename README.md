# Freqd Out

A feedback-suppression plugin by SJAM Audio, for use in Waves SuperRack and other plugin hosts.

## How it works

One process, run and set:

1. Set the **Low limit** to your channel's high-pass frequency (30–400 Hz).
2. Press **START**. Raise the channel gain gradually while the plugin rings out the system, finds feedback frequencies and places notches (up to 48).
3. The run ends by itself (gain ceiling reached, out of notches, or time limit) or when you press **STOP**. The status line says which. All notches are then locked with an extra safety cut.
4. Press **START** again at any time to add notches; existing notches are kept.

Close frequencies are merged into one wider notch as the bank fills. Drag a notch to cut deeper (24 dB max), use the mouse wheel for Q, double-click to switch a notch on or off. Hover over a notch to see its frequency.

## Repository

- `Source/` the plugin (JUCE 8)
- `CMakeLists.txt` build; VST3 by default, other formats opt-in (see the comments in the file)
- `.github/workflows/main.yml` official macOS VST3 installer build
- `.github/workflows/build-matrix.yml` manual cross-platform build scaffold
- `docs/` roadmap, architecture and the desk-recipe format
- `core/`, `hardware/` placeholders for the JUCE-free DSP library and the pedal

## Freqd Out Multi v7.8: a ring-out paced like a human one

Based on Steve's own ring-outs (Little Buildings, and Fender's soundcheck), where rings took 1-2 s to build, came in clusters at about the same gain, and the same pitch came back several times as the gain went up.

- **Starts near the edge.** The channel is gained a few dB short of feedback, so the first 6 dB above unity creep slowly (0.5 dB every 0.75 s), and so does anywhere within 3 dB of where the last ring happened.
- **Keeps pushing until a push is clean.** After the quiet hold at the ceiling, if that push found anything (a new notch, or a pitch coming back and being cut deeper), it drops 9 dB under the ceiling and pushes again. The run ends after a push that finds nothing, or after 4 pushes.
- The installer also removes v7.7.

## Freqd Out Multi v7.7: close notes for the Lab

Logging only: nothing here changes what the plugin does to the sound.

- **Close notes.** During a ring-out, a pitch that keeps climbing just under the detection threshold (within 8 dB of it, clearly above its own half-second average for about a third of a second) is logged to the Lab as a `close_note` event. Steady room tones and noise wobble don't count, and pitches already notched are skipped.
- **Build-ups.** If a close note is followed by a notch at the same pitch within 5 s, the two become one Lab event timed at the start of the build-up, with the moment the notch went in as `obvious=` (the format Feedback Lab v4.4 trains on).
- Close notes get a moment of their own in the Lab, so a Y/N never lumps one in with a real notch.
- The Lab capture is now tested on every build (`tests/capture_test.cpp`), as well as the analyser.
- The installer also removes v7.5 and v7.6.

## Freqd Out Multi v7.6 (and Freqd Out v4.5): resizable window

- **The window can now be resized**: drag the corner (or the host's window edge). It keeps its shape and scales from about a third of its normal size up to 150%, so it can be shown small in a rack. Nothing inside changed.

## Freqd Out Multi v7.5: pushes further, holds longer

From the Little Buildings ring-out (28 Dec 2026): both runs ended at the gain ceiling after about 30 s with 4 notches, while a manual ring-out of the same room found about 14 ringing frequencies.

- **Test gain goes up to +24 dB** (was +18), and the default is now +18 dB (was +12).
- **Slower in the last 6 dB.** The ramp climbs 0.5 dB every 0.25 s until it is 6 dB short of the ceiling, then every 0.75 s, so slow-building rings (low-mids especially) have time to show before the run moves on.
- **Holds 8 s at the ceiling** (was 3 s) before the run counts as done. Any ring during the hold restarts it.
- The installer also removes v7.4.

## Freqd Out Multi v7.1: one ring, one notch

Fixes the "too many notches too close together" problem found at a real soundcheck.

- **Distortion products are ignored.** When a howl clips the PA, its harmonics (2x up to 24x) used to look like new feedback frequencies. In testing, one clipping 1.1 kHz howl raised 7 notch candidates in v7.0; v7.1 raises one, at 1.1 kHz.
- **Voice and instrument partials are ignored.** A peak at a whole-number multiple of a louder-or-similar peak that swells along with it is a partial, not a ring. A real ring that happens to sit over a steady bass note or room tone is still caught, because they don't move together.
- **A drifting ring follows its notch.** If a ring moves within 2 semitones of a notch placed or deepened in the last second, and nothing is still ringing at that notch's own frequency, a floating notch moves onto it (a latched or wide one widens to cover both) instead of a new notch going in beside it. Two rings sounding at once still get a notch each.
- **Tested on every build**: `tests/analyzer_rings_test.cpp` runs before the plugin compiles (v7.0 fails 2 of its 7 checks).
- The installer now also removes v7.0, so hosts only see one Freqd Out Multi.

## Freqd Out Multi v7.0: desk first and sequential ring-outs (Allen & Heath Qu)

With a Qu connected to the Mac over USB, Freq'd Out can put its cuts on the **desk's GEQ** instead of in the plugin, so the ring-out still works with the Mac unplugged.

- **Desk first**: when feedback starts, Freq'd Out still catches it instantly with its own notch. Then it cuts the nearest GEQ band on the chosen output 3 dB, waits for the desk, lets go of its notch and listens for 2 s. If it rings again, the plugin catches it again and the band goes down another 3 dB, up to **Max desk cut** (3-12 dB, default 9). If the desk can't hold it, the plugin notch stays.
- **Desk GEQ**: Main LR, Mix 1-4, Mix 5-6, 7-8 or 9-10.
- **Your settings are safe**: during the 5 s Listen, Freq'd Out asks the desk for its current GEQ (the same SysEx request as `qu_geq.py dump`). It only changes bands it could read, and **Undo desk** puts exactly those values back, room curve included. If the desk doesn't answer, desk first leaves the desk alone for that run.
- **Sequence**: tick the outputs to ring out (LR, M1-M4, 5-6, 7-8, 9-10) and press START. Each output is rung out in turn, with only that output unmuted on the desk, and its cuts going on its own GEQ. At the end, or on Stop / Reset, every output in the sequence is unmuted again.
- The desk link uses the Qu's MIDI channel 1 (the desk's default), and the first MIDI port with "Qu" in its name.

## Keyboard control

Click any knob or slider, then use **Up / Down** to nudge it: 1% of its travel per press, **Shift** for fine (0.1%), **Cmd** for coarse (10%). Hold the key to keep it moving, and press **Esc** to let go. A run of presses records as one automation move. On the notch strip, click a notch, then Up / Down gives it less / more cut.
