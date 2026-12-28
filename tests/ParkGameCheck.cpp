// My Theme Park without a window: the coaster's parts join smoothly and keep clear of each
// other, too slow a train is told so, a loop turns the riders over, what is sold is paid back,
// a new player's way through the shop gives five stars in 8 to 30 minutes, riding and shooting
// pays, a park saved is the same park again, and its sounds are heard and never clip.
#include "ParkGame.h"
#include "ParkSound.h"
#include "TourAudio.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "Expect.h"

namespace
{
using Buy = ParkGame::Buy;
using Part = CoasterLine::Part;
constexpr float kFrame = 1.0f / 30.0f;

float apart(const Pnt3f &a, const Pnt3f &b)
{
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) +
                     (a.z - b.z) * (a.z - b.z));
}

float along(const Pnt3f &a, const Pnt3f &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// The least distance between two places of the line that are not beside each
// other, and the sharpest turn from one unit to the next.
void look(const CoasterLine &line, float &closest, float &turn, float &low)
{
    const int count = static_cast<int>(line.length());
    std::vector<CoasterLine::Place> all;
    for (int i = 0; i < count; ++i)
        all.push_back(line.place(static_cast<float>(i)));
    for (int i = 0; i < count; ++i)
    {
        const CoasterLine::Place &a = all[static_cast<size_t>(i)];
        const CoasterLine::Place &b = all[static_cast<size_t>((i + 1) % count)];
        turn = std::fmin(turn, std::fmin(along(a.forward, b.forward), along(a.up, b.up)));
        low = std::fmin(low, a.at.y);
        for (int k = i + 14; k < count && k < i + count - 14; ++k)
            closest = std::fmin(closest, apart(a.at, all[static_cast<size_t>(k)].at));
    }
}

void checkLine()
{
    float closest = 1000.0f, turn = 1.0f, low = 1000.0f;
    for (int plot = 0; plot < CoasterLine::kPlots; ++plot)
        for (int part = 0; part < CoasterLine::kParts; ++part)
        {
            CoasterLine line;
            const std::vector<Part> parts(20, static_cast<Part>(part));
            line.build(plot, CoasterLine::kLifts - 1, parts);
            look(line, closest, turn, low);
        }
    std::printf("  parts: %.1f apart, %.0f degrees a unit at most, %.1f above the ground\n",
                static_cast<double>(closest), static_cast<double>(std::acos(turn) * 57.3f),
                static_cast<double>(low));
    expect(closest > 4.4f && low > 1.0f, "no part runs into itself, its neighbours or the ground");
    expect(turn > 0.905f, "the rails bend and turn over softly, from part to part as well");

    CoasterLine line;
    line.build(0, 0, {Part::Loop});
    expect(!line.runs() && line.stuck() == CoasterLine::kFirst, "a low lift is not enough to loop");
    line.build(0, 1, {Part::Loop});
    float lowest = 1.0f;
    for (float s = 0.0f; s < line.length(); s += 1.0f)
        lowest = std::fmin(lowest, line.place(s).up.y);
    expect(line.runs() && lowest < -0.95f && line.facts().over == 1,
           "a higher one is, and the riders hang upside down in it");
    line.build(0, 1, {Part::Hill, Part::Hill, Part::Hill, Part::Hill, Part::Helix, Part::Loop});
    const bool late = line.runs();
    line.build(0, 1, {Part::Loop, Part::Helix, Part::Hill, Part::Hill, Part::Hill, Part::Hill});
    expect(!late && line.runs(), "the order counts: what needs speed goes first");
}

// Buys as somebody would who tries what is new, and sells nothing.
void playShop(ParkGame &game, bool rides)
{
    int stars = 1, spot = 0, turn = 0;
    float nextRide = 40.0f;
    game.start();
    while (!game.finished() && game.seconds() < 3600.0f)
    {
        game.advance(kFrame);
        if (game.stars() > stars)
        {
            stars = game.stars();
            std::printf("  park: %d stars at %.0f s, %d guests, excitement %.1f, %d coins\n", stars,
                        static_cast<double>(game.seconds()), game.guests(),
                        static_cast<double>(game.excitement()), game.coins());
        }
        if (game.riding())
        {
            // hits every other balloon
            const CoasterLine::Place p = game.line().place(game.distance());
            for (size_t i = 0; i < game.balloons().size(); i += 2)
                if (game.balloons()[i].popped < 0.0f && apart(game.balloons()[i].at, p.at) < 30.0f)
                {
                    const Pnt3f &at = game.balloons()[i].at;
                    Pnt3f way(at.x - p.at.x, at.y - p.at.y, at.z - p.at.z);
                    way.normalize();
                    game.shoot(p.at, way);
                }
        }
        else if (rides && game.seconds() > nextRide)
        {
            game.ride();
            nextRide = game.seconds() + 150.0f;
        }
        // (time to look at what there is)
        if (++turn % 120 != 0)
            continue;
        game.demoBuy(spot);
    }
}

void checkPlay()
{
    ParkGame game;
    playShop(game, false);
    const float idle = game.finishedAt();
    std::printf("  park: never riding, five stars after %.0f s, medal %d\n",
                static_cast<double>(idle), game.medal());
    expect(game.finished() && idle > 480.0f && idle < 1800.0f,
           "buying what there is makes five stars in 8 to 30 minutes");
    playShop(game, true);
    std::printf("  park: riding too, five stars after %.0f s, medal %d\n",
                static_cast<double>(game.finishedAt()), game.medal());
    expect(game.finished() && game.finishedAt() < idle, "riding it oneself is sooner there");

    const std::string text = game.write();
    ParkGame again;
    expect(again.read(text) && again.write() == text, "a park saved is the same park again");
    expect(!again.read("nonsense") && again.write() == text, "what is no park changes nothing");
    expect(again.read("park 1\nparts 8 8 8 8 8 8\ncoins -5\nstars 99\ncoaster 9 -1 x\nitem 77\n") &&
               again.line().runs() && again.coins() >= 0 && again.stars() <= ParkGame::kStars,
           "a spoiled file is mended");
}

void checkShop()
{
    ParkGame game;
    game.start();
    const int before = game.coins();
    const int at = CoasterLine::kFirst + 1;
    expect(game.build(Buy::Hill, at) && game.partAt(at) == Part::Hill && game.coins() > before - 60,
           "a hill is built, and the first job is paid");
    const int with = game.coins();
    expect(!game.build(Buy::Hill, at) && game.sell(at) && game.coins() == with + 60,
           "selling pays the whole price back");
    expect(!game.build(Buy::Loop, at) && game.partAt(at) == Part::None,
           "what the park has no stars for is not built");
    const float plain = game.excitement();
    game.build(Buy::Hill, at);
    const ParkGame::Trial trial = game.tryPart(Buy::Hops, at + 1);
    expect(trial.fine && game.build(Buy::Hops, at + 1) &&
               std::fabs(game.excitement() - trial.excitement) < 0.001f && trial.excitement > plain,
           "the shop says rightly how exciting it will be");
    game.ride();
    int seen = 0;
    while (game.riding() && seen++ < 30 * 120)
        game.advance(kFrame);
    expect(!game.riding() && game.sinceRide() < 1.0f, "a ride goes once round and ends");
}

// Does what the first steps say and nothing else.
void checkSteps()
{
    ParkGame game;
    game.start();
    std::string why, last;
    while (game.step() > 0 && game.seconds() < 600.0f)
    {
        Buy about = Buy::Count;
        const std::string text = game.stepText(about);
        if (text != last)
            std::printf("  step %d at %.0f s: %s\n", game.step(),
                        static_cast<double>(game.seconds()), text.c_str());
        last = text;
        if (game.step() == 2 && !game.riding())
            game.ride();
        else if (about != Buy::Count && game.canBuy(about, why))
        {
            if (!ParkGame::part(about))
                game.buy(about);
            else
                for (int at = CoasterLine::kFirst; at < CoasterLine::stretches(game.plot()); ++at)
                    if (game.partAt(at) == Part::None && game.couldGo(about, at) &&
                        game.build(about, at))
                        break;
        }
        game.advance(kFrame);
    }
    expect(game.step() == 0 && game.stars() >= 2 && game.line().facts().over > 0,
           "who does as the first steps say turns the guests upside down");
    expect(game.seconds() < 360.0f, "... within six minutes");
}

// The loudest sample in so many seconds of sound.
int loudest(double &clock, double seconds)
{
    std::vector<std::int16_t> block(static_cast<size_t>(TourAudio::frames) * 2u);
    int most = 0;
    for (const double end = clock + seconds; clock < end;
         clock += static_cast<double>(TourAudio::frames) / static_cast<double>(TourAudio::rate))
    {
        ParkSound::render(clock, block.data());
        for (const std::int16_t sample : block)
            most = (std::max)(most, std::abs(static_cast<int>(sample)));
    }
    return most;
}

void checkSound()
{
    using ParkSound::Sound;
    double clock = 0.0;
    ParkSound::set(0.0f, 1.0f, false);
    expect(loudest(clock, 1.0) < 40, "a park where nothing moves is quiet");
    bool heard = true;
    for (int i = static_cast<int>(Sound::Click); i <= static_cast<int>(Sound::Star); ++i)
    {
        ParkSound::play(static_cast<Sound>(i));
        const int most = loudest(clock, 0.6);
        heard = heard && most > 1500 && most < 26000;
        loudest(clock, 2.4);
    }
    expect(heard, "each sound is heard and none is too loud");
    ParkSound::set(40.0f, 1.0f, false);
    const int fast = loudest(clock, 1.0);
    ParkSound::set(11.0f, 1.0f, true);
    loudest(clock, 1.0);
    const int lift = loudest(clock, 1.0);
    std::printf("  sound: %d at full speed, %d on the lift\n", fast, lift);
    expect(fast > 1500 && fast < 26000 && lift > 800 && lift < 26000,
           "the wheels and the chain are heard");
    ParkSound::set(0.0f, 0.0f, false);
    loudest(clock, 1.0);
    expect(loudest(clock, 0.5) < 60, "and they stop with the train");
}
} // namespace

int main()
{
    checkLine();
    checkShop();
    checkPlay();
    checkSteps();
    checkSound();
    return failures == 0 ? 0 : 1;
}
