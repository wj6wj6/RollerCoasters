// Dragon Express without a window: every ride comes to its end by itself, whoever does nothing
// has its first star, whoever aims has all three; the first fork must be changed; a wrong way ends
// nothing; the dragon is beaten by one who shoots, gets away from one who does not and is weaker
// the next time; what was reached is written, read back and opens the next ride; and every tune
// and noise sounds and none is too loud.
#include "QuestGame.h"
#include "QuestSound.h"
#include "TourAudio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "Expect.h"

namespace
{
void expect(bool ok, const std::string &what)
{
    ::expect(ok, what.c_str());
}

constexpr float kFrame = 1.0f / 30.0f;

bool nothing(const Pnt3f &)
{
    return false;
}

// Turns to what is worth it at so many degrees a second, and presses the
// button every so often. 0 degrees: hands off.
void play(QuestGame &game, int stage, unsigned int seed, float degrees, float every, int tired = 0)
{
    game.start(stage, seed, nothing, tired);
    Pnt3f looks = game.path().place(game.along()).forward;
    float since = 0.0f;
    while (!game.over() && game.seconds() < 300.0f)
    {
        game.advance(kFrame, nothing);
        if (degrees <= 0.0f)
            continue;
        since += kFrame;
        game.pilot();
        const RidePath::Place here = game.path().place(game.along());
        const Pnt3f eye = here.at + here.up * 3.0f + here.forward * 3.0f;
        Pnt3f way = here.forward;
        game.wish(eye, looks, nothing, way);
        const float cosine =
            std::max(-1.0f, std::min(1.0f, looks.x * way.x + looks.y * way.y + looks.z * way.z));
        const float off = std::acos(cosine);
        const float most = degrees * 0.0174533f * kFrame;
        looks = looks + (way + looks * -1.0f) * (off > most ? most / off : 1.0f);
        looks.normalize();
        const QuestGame::Sighted on = game.sighted(eye, looks, nothing);
        if (since < every ||
            (!on.shot() && (on.sight < 0 || on.stars <= game.pictureStars(on.sight))))
            continue;
        game.press(eye, looks, nothing);
        since = 0.0f;
    }
}

void checkRides()
{
    for (int stage = 0; stage < QuestCourse::kLast; ++stage)
    {
        const std::string name = QuestCourse::course(stage).name;
        QuestGame idle, good;
        play(idle, stage, 1, 0.0f, 1.0f);
        play(good, stage, 2, 150.0f, 0.25f);
        std::printf("  %-13s idle %d in %.0f s, good %d in %.0f s (%d hits, photos %d %d %d)\n",
                    name.c_str(), idle.score(), static_cast<double>(idle.seconds()), good.score(),
                    static_cast<double>(good.seconds()), good.hits(), good.pictureStars(0),
                    good.pictureStars(1), good.pictureStars(2));
        expect(idle.over() && idle.stars() == 1 && idle.hits() == 0,
               name + ": hands off, it still comes home with a star");
        expect(good.stars() == 3, name + ": all three stars can be had");
        expect(good.seconds() > 45.0f && good.seconds() < 100.0f && idle.seconds() < 110.0f,
               name + ": about a minute");
        expect(good.pictureStars(0) + good.pictureStars(1) + good.pictureStars(2) >= 5,
               name + ": its pictures can be taken on the way");
        expect(good.wrongWays() == 0, name + ": the clear way can be told in time");
    }
}

void checkForks()
{
    for (unsigned int seed = 1; seed <= 4; ++seed)
    {
        QuestGame game;
        game.start(0, seed, nothing);
        const int blocked = game.fork(0).blocked;
        expect(game.side(0) == blocked && game.fork(0).shown,
               "the first fork is set wrong, and says so");
        // back and forth, and at last to the clear way
        for (const int side : {1 - blocked, blocked, 1 - blocked})
            game.steer(side);
        const float before = game.along();
        while (!game.fork(0).met && !game.over())
            game.advance(kFrame, nothing);
        expect(game.fork(0).taken == 1 - blocked && game.rightWays() == 1 &&
                   game.wrongWays() == 0 && game.along() > before,
               "the train goes where the points are set");
    }
    QuestGame game;
    game.start(0, 1, nothing);
    while (!game.fork(0).met && !game.over())
        game.advance(kFrame, nothing);
    expect(game.wrongWays() == 1 && !game.over() && game.sinceBlow() < 1.0f && game.row() == 0,
           "a wrong way costs the row and no more");
    expect(game.nextFork() != 0, "a fork that is behind cannot be set again");
}

void checkDragon()
{
    constexpr int kLast = QuestCourse::kLast;
    QuestGame idle, good, weak, tired;
    play(idle, kLast, 1, 0.0f, 1.0f);
    play(good, kLast, 2, 150.0f, 0.25f);
    play(weak, kLast, 3, 45.0f, 0.7f);
    play(tired, kLast, 3, 45.0f, 0.7f, 60);
    for (const QuestGame *const game : {&idle, &good, &weak, &tired})
        std::printf("  the dragon: %s after %.0f s, %d points, %d stars, %d of %d burnt ways, %d "
                    "hits, %d hearts left\n",
                    game->beaten() ? "beaten" : "away  ", static_cast<double>(game->seconds()),
                    game->score(), game->stars(), game->wrongWays(),
                    game->wrongWays() + game->rightWays(), game->hits(), game->hearts());
    expect(idle.over() && !idle.beaten() && idle.stars() == 0,
           "it gets away from who does nothing");
    expect(good.over() && good.beaten() && good.stars() == 3, "a good shot beats it");
    expect(weak.beaten() && weak.stars() >= 1, "a slow one, too");
    expect(tired.beaten() && tired.seconds() < weak.seconds(), "a tired one is beaten sooner");
    const float hour = good.hour();
    expect(hour > 5.0f && hour < 8.0f && idle.hour() > 20.0f, "beaten, it gives the morning back");
}

void checkRecord()
{
    QuestRecord record;
    expect(record.open() == 1 && record.allStars() == 0, "at first there is one ride");
    QuestGame game;
    play(game, 0, 2, 150.0f, 0.25f);
    expect(record.add(game) && record.open() == 2 && record.stars[0] == 3 && record.pages() > 0,
           "a ride with a star opens the next");
    QuestGame worse;
    play(worse, 0, 1, 0.0f, 1.0f);
    expect(!record.add(worse) && record.stars[0] == 3 && record.best[0] == game.score(),
           "a worse ride takes nothing away");
    record.ended = true;
    QuestRecord again;
    again.read(record.write());
    bool same = again.ended;
    for (int i = 0; i < QuestCourse::kStages; ++i)
        same = same && again.stars[i] == record.stars[i] && again.best[i] == record.best[i];
    for (size_t i = 0; i < sizeof(record.pictures) / sizeof(record.pictures[0]); ++i)
        same = same && again.pictures[i] == record.pictures[i];
    expect(same, "the record is read as it was written");
    for (const char *const text :
         {"", "what", "quest 1\nride 9 3 3 3 3 3\n", "quest 1\nride -1 9 9999 9 9 9\nride",
          "quest 1\nride 1 77 -5 8 8 8\n"})
    {
        QuestRecord odd;
        odd.read(text);
        bool sane = odd.open() >= 1 && odd.open() <= 2 && odd.allStars() <= 3;
        for (const int page : odd.pictures)
            sane = sane && page >= 0 && page <= 3;
        for (const int best : odd.best)
            sane = sane && best >= 0;
        expect(sane, "a broken record does no harm");
    }
}

// The loudest and the mean of so many seconds from there on
void measure(double from, double seconds, int &most, double &mean)
{
    std::vector<std::int16_t> out(static_cast<size_t>(2 * TourAudio::frames));
    double sum = 0.0;
    int count = 0;
    most = 0;
    const int blocks = static_cast<int>(seconds * TourAudio::rate / TourAudio::frames);
    for (int k = 0; k < blocks; ++k)
    {
        QuestSound::render(from + static_cast<double>(k) * TourAudio::frames / TourAudio::rate,
                           out.data());
        for (const std::int16_t v : out)
        {
            most = std::max(most, std::abs(static_cast<int>(v)));
            sum += static_cast<double>(v) * v;
            ++count;
        }
    }
    mean = std::sqrt(sum / count);
}

void checkSound()
{
    int most = 0;
    double mean = 0.0;
    for (int tune = 0; tune <= QuestSound::kMap; ++tune)
    {
        QuestSound::Mood mood;
        mood.tune = tune;
        mood.speed = tune == QuestSound::kMap ? 0.0f : 1.0f;
        mood.loud = tune == QuestCourse::kLast;
        QuestSound::mood(mood);
        measure(0.0, 3.0, most, mean);
        std::printf("  tune %d: loudest %d, mean %.0f\n", tune, most, mean);
        expect(mean > 700.0 && most < 26000, "a tune is heard, and not cut off");
    }
    QuestSound::mood(QuestSound::Mood());
    for (int i = 0; i <= static_cast<int>(QuestGame::Event::Arrived); ++i)
    {
        double quiet = 0.0;
        QuestSound::hush();
        measure(40.0, 0.4, most, quiet);
        QuestSound::play(static_cast<QuestGame::Event>(i), 40.0 - 0.15, 3);
        measure(40.0, 0.4, most, mean);
        std::printf("  event %d: loudest %d, mean %.0f over %.0f\n", i, most, mean, quiet);
        expect(mean > 1.1 * quiet && most < 26000, "each thing that happens is heard");
    }
    QuestSound::hush();
}
} // namespace

int main()
{
    checkRides();
    checkForks();
    checkDragon();
    checkRecord();
    checkSound();
    return failures == 0 ? 0 : 1;
}
