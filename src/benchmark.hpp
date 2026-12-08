#pragma once
// "Run benchmark" button: pushes synthetic 1080p frames through the Recorder with the CURRENT settings and reports frames per second.
// It measures the encoder side only (colour conversion + queue + encoder), not the game's own rendering, which is what makes heavy
// levels slow. The numbers say whether a level that renders fast would still be held back by the encoder on this device.
#include <filesystem>
#include <string>

namespace bench {
struct Params {
    int width = 1920, height = 1080, fps = 60, frames = 120;
    std::filesystem::path file; // temporary output, deleted when done
};
struct Result {
    bool ok = false;
    std::string error, setup; // setup: what the settings resolved to on this device
    int frames = 0;
    double seconds = 0, fps = 0;
};
Result run(const Params& p);

// Toast text. Past 300 frames per second the benchmark gets a little cocky (an Easter egg: nothing else changes).
std::string summary(const Result& r, int targetFps);
std::string easterEgg(double fps); // "" below 300 fps
} // namespace bench
