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

## Freqd Out Multi v7.0: desk first and sequential ring-outs (Allen & Heath Qu)

With a Qu connected to the Mac over USB, Freq'd Out can put its cuts on the **desk's GEQ** instead of in the plugin, so the ring-out still works with the Mac unplugged.

- **Desk first**: when feedback starts, Freq'd Out still catches it instantly with its own notch. Then it cuts the nearest GEQ band on the chosen output 3 dB, waits for the desk, lets go of its notch and listens for 2 s. If it rings again, the plugin catches it again and the band goes down another 3 dB, up to **Max desk cut** (3-12 dB, default 9). If the desk can't hold it, the plugin notch stays.
- **Desk GEQ**: Main LR, Mix 1-4, Mix 5-6, 7-8 or 9-10.
- **Your settings are safe**: during the 5 s Listen, Freq'd Out asks the desk for its current GEQ (the same SysEx request as `qu_geq.py dump`). It only changes bands it could read, and **Undo desk** puts exactly those values back, room curve included. If the desk doesn't answer, desk first leaves the desk alone for that run.
- **Sequence**: tick the outputs to ring out (LR, M1-M4, 5-6, 7-8, 9-10) and press START. Each output is rung out in turn, with only that output unmuted on the desk, and its cuts going on its own GEQ. At the end, or on Stop / Reset, every output in the sequence is unmuted again.
- The desk link uses the Qu's MIDI channel 1 (the desk's default), and the first MIDI port with "Qu" in its name.
