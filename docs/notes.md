# Notes
Measurement maths: Source/dsp/CaptureDsp.h (JUCE-free, own double-precision FFT), tested by tests/CaptureTest.cpp.
The audio thread only plays the stimulus and records into buffers set aside before the start; deconvolution, post-processing and
file writing run on a worker thread. Sweep: regularised spectral division (FFT size up to 2^24). MLS: average of all periods but
the first, circular cross-correlation through the FFT, with the exact DC correction.
