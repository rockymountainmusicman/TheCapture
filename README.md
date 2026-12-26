# TheCapture

Impulse-response capture as a VST3 plugin and standalone app. Put it on a track in your DAW: it plays a test signal on the track's
output, which goes to the gear (or a loudspeaker), and records the track's input, which comes back from the gear (or a microphone).
It then works out the impulse response and saves it as WAV or text files, ready for a convolution plugin or The Workshop's
The Sculptor.

This is an independent design built on the standard measurement methods (exponential sine sweep and maximum length sequences). It is
not affiliated with or endorsed by any other maker of measurement software.

## Setting up in a DAW
1. Make a stereo (or mono) audio track and put TheCapture on it.
2. Set the track's **output** to the interface outputs that feed the gear, and its **input** to the interface inputs the gear comes back on.
3. Turn **input monitoring** on for the track (record-arm it if your DAW needs that), so the plugin hears the input while the transport
   is stopped. Turn any monitor mix on the interface down, so the input is not also sent straight to the outputs.
4. Click **Start**. The meters show the test signal going out and the gear coming back; keep the input below 0 dB.

The capture is made at the sampling rate the plugin runs at, shown at the top of the window: in a DAW that is the project's rate
(change it in the DAW), in the standalone app it is set under **Options** (top left of the window) / **Audio/MIDI Settings**.

If the progress stops with "No audio is arriving", the DAW is not running the plugin: turn input monitoring on, or start the transport.
The standalone app works the same way with the interface chosen in Options / Audio settings (on Windows, ASIO or
"Windows Audio (Exclusive Mode)").

## Measurement
* **Signal**: *Sine sweep* (20 Hz to just under half the sampling rate, exponential) is the safe choice for loudspeakers, amps, cabinets
  and reverbs: harmonic distortion is pushed out of the response. *MLS* (sounds like noise) needs a strictly linear, unchanging device
  and the same interface for playing and recording; more repeats average away background noise.
* **Sweep time** (0.1 to 60 s): at least as long as the decay of what you measure. **MLS length**: 255 to 1,048,575 samples, at least as
  long as the decay (the response is this long). **MLS repeats**: 2 to 10; the first period lets the device settle, the rest are averaged.
* **Level** (-96 to 0 dB), **Gap** (silence after each output so the decay can finish), **Start delay** (before the first signal).
* **Outputs**: 1 (the signal plays on both outputs) or 2 (left, then right). **Inputs**: 1 or 2. Two outputs and two inputs make a
  true stereo response (LL, LR, RL, RR).
* The response is sweep time + gap long for a sweep, and MLS length long for MLS.

## Processing
* **Natural decay**: finds where the tail sinks into the measurement noise and fades the rest at the tail's own decay rate (fitted from
  5 dB below the peak to 10 dB above the noise), so the response ends naturally instead of in hiss. Reports the RT60, the noise floor
  and where the fade starts.
* **Auto crop** with a **threshold**: cuts what is below the threshold (relative to the loudest sample of all channels) before the start
  and after the end. All channels are cropped the same.
* **Normalize**: the loudest sample of all channels to 0 dB, with the same gain on every channel.
* **Remove latency**: connect output 1 straight to input 1 with a cable and click **Measure latency**. The round trip through the DAW and
  the interface is stored (for that sampling rate) and taken off the start of every later capture, so a cabinet IR starts on its first sample.
* **Min input**: if an input peaks below this level, no files are written (a muted microphone or a loose cable). -150 dB turns it off.

## Files
* **Folder** (default *Documents / TheCapture*) and **File name**.
* **Format**: WAV 24-bit, 16-bit, 32-bit float, or text (one sample per line, channels separated by tabs).
* **Save as**: one file (stereo, or 4-channel true stereo), one file per output, **separate L and R mono files** (`name_L.wav`,
  `name_R.wav`; true stereo gives `_LL`, `_LR`, `_RL`, `_RR`), or both the single file and the mono files. Mono files load straight
  into The Workshop's *Left only* and *Right only* slots.
* **True stereo order**: LL LR RL RR, LL RR LR RL, or LL LR RR RL.
* Without **Overwrite files**, a new capture never replaces a file: the set gets the next number (`capture 2`, ...).
* **Copy to The Workshop IR library** also puts the WAV files in *AppData / Roaming / The Workshop / IRs*, where The Sculptor's load
  dialog starts.

## Build
Push to GitHub; the Actions workflow builds the VST3 and standalone app (Windows, macOS, Linux) with JUCE 8, runs the measurement test
(sweep, MLS, true stereo and natural decay against a simulated device) and builds a Windows installer. Manufacturer: Umberfield Audio (`uFx1`),
plugin code `Capt`.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release
    ctest --test-dir build -C Release

## Installing (Windows, Mac and Linux)

Every push builds all three on GitHub. Open the run under **Actions** and download from its artifacts:

- **TheCapture-Windows** (from *Build*): run `TheCapture-Setup.exe`. The VST3 goes to `C:\Program Files\Common Files\VST3\Umberfield Audio`, the app to
  `C:\Program Files\Umberfield Audio`, with a Desktop shortcut if you want one.
  A copy from before the Umberfield Audio folder is removed. The bare VST3 is in the download too.
- **TheCapture-Mac** (from *Build Mac*): open `TheCapture-Mac.pkg`, for Intel and Apple Silicon, macOS 11 or later. It installs the VST3, the Audio
  Unit (Logic, GarageBand), and the app in *Applications / Umberfield Audio* with a Desktop shortcut if you want one. It is not signed with an Apple developer account, so the first time macOS
  blocks it: open *System Settings > Privacy & Security* and click *Open Anyway*.
- **TheCapture-Linux** (from *Build*): unpack `TheCapture-Linux.tar.gz` and run `./install.sh`. The VST3 goes to `~/.vst3/Umberfield Audio`, the app to
  the applications menu, with a Desktop shortcut if you want one.
  `./install.sh --uninstall` removes it. Built on Ubuntu 24.04 (needs glibc 2.39 or later).

## Bookends

The strip along the bottom puts the two amplifiers of Umberto's hand-built pedal around the whole plugin: a MOSFET booster with a
fixed 5k resistor in front and a Fetzer Valve JFET stage behind, with a volume knob ahead of the JFET. It is off by default and then a plain wire, so songs
saved before it sound the same. **Volume** at 0 dB is as loud as without Bookends; higher is louder and warmer. Switched on, the
two stages add about one sample of delay (0.02 ms), which is not reported to the host. Factory presets leave the strip as it is.
