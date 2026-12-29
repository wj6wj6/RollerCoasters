#pragma once
#include <cstdint>
#include <memory>

namespace TourAudio
{
constexpr int rate = 24000;
constexpr int frames = 480;
// Stereo signed 16-bit PCM, indexed by actual ride time. No device needed.
void render(double seconds, std::int16_t *output);

class Player
{
  public:
    Player();
    ~Player();
    void update(double seconds, bool restart);

  private:
    struct Worker;
    std::unique_ptr<Worker> worker;
    bool unavailable = false;
};
} // namespace TourAudio
