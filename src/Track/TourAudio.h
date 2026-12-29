#pragma once
#include <cstdint>
#include <memory>

namespace TourAudio
{
constexpr int rate = 24000;
constexpr int frames = 480;
// Stereo signed 16-bit PCM, indexed by actual ride time. No device needed.
void render(double seconds, std::int16_t *output);

// Plays what `sound` works out (render(), or a mini game's own song) in step
// with the time it is told; below 0 it is silent.
class Player
{
  public:
    using Render = void (*)(double seconds, std::int16_t *output);
    explicit Player(Render sound = render);
    ~Player();
    void update(double seconds, bool restart);

  private:
    struct Worker;
    Render sound;
    std::unique_ptr<Worker> worker;
    bool unavailable = false;
};
} // namespace TourAudio
