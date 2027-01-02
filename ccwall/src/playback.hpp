#pragma once
#include <string>
namespace cc {
struct PlaybackSettings {
    bool paused, muted;
    double volume,speed,brightness,contrast,saturation,hue;
    std::string fit;
};
struct PlaybackStats { std::string codec,decoder; double fps=0; };
// Non-owning control surface. The monitor slot owns the player and its HWND.
class Playback {
public:
    virtual ~Playback() = default;
    virtual bool Load(const std::string& path) = 0;
    virtual void Apply(const PlaybackSettings&) = 0;
    virtual PlaybackStats Stats() const = 0;
};
}
