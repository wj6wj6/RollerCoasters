/************************************************************************
     File:        ExpeditionCutscene.h

     Comment:     What of the expedition of Light the Archipelago is only
                  watched (docs/expedition-design.md, 3.2, 3.4 and 3.7), all of
                  it from the train and in the world as it is:

                  * the opening, a minute and a half in ten shots, each with a
                    camera of its own (introTakes()): a morning at Glimmer
                    Central, out of it with a full train, over the town, along
                    the coast and over the strait (Days); into the mountain,
                    where the seats empty, the instruments fall silent one by
                    one and in the dark the years go by, the railway's and the
                    world's (Years: EraLayer::takeFlip(), worldEra()); and out
                    of the same mouth one engine alone in the rain, back through
                    the ruin of the station it set out from, to the first
                    bridge behind that, broken (Alone). The last shot ends in
                    the driving camera: there the player goes on without a cut;
                  * the finale, a minute and a half, at the observatory: its
                    light runs over all the player's rails (Lights), a ride
                    through every grand station that has its rails back
                    (Parade), and home to Glimmer Central (Home). Nobody has to
                    be aboard for it.

                  When a town's stop is reached nothing is played (watch()):
                  the train stays the player's.

                  It drives JourneyGame's train (lead(), place()), turns the
                  ages (EraLayer), lets instruments come and go (JourneySound)
                  and says where the camera is; JourneyPlay shows that. A key
                  held skips any of them, to the very same end.

                  No window and no graphics here:
                  tests/ExpeditionPlayCheck.cpp.

*************************************************************************/
#pragma once

#include <functional>
#include <vector>

#include "ExpeditionPuzzles.h"
#include "JourneyGame.h"
#include "RailNetwork.h"
#include "Utilities/Pnt3f.H"

// A way over rails, edge by edge.
class RailWay
{
  public:
    struct Step
    {
        RailNetwork::Edge edge;
        bool on = true;      // from its a to its b
        float starts = 0.0f; // along the way
    };
    // As a train goes (it cannot turn at an anchor), past all of `through` in
    // that order and on to the last of them. The shorter one of those that
    // leave `from`. Empty: there is none.
    static RailWay ride(const RailNetwork &net, int from, const std::vector<int> &through);
    // The same for a train that is on its way: `along` from the edge's a.
    static RailWay ride(const RailNetwork &net, int edge, bool on, float along,
                        const std::vector<int> &through);
    // For a light, that turns where it likes.
    static RailWay shortest(const RailNetwork &net, int from, int to);
    // Through an anchor, with so much before and after it if there is as much;
    // rather over the player's own rails. `middle`: how far along the anchor is.
    static RailWay past(const RailNetwork &net, int anchor, float before, float after,
                        float &middle);

    bool empty() const
    {
        return m_steps.empty();
    }
    float length() const
    {
        return m_length;
    }
    const std::vector<Step> &steps() const
    {
        return m_steps;
    }
    // There, looking along it.
    RailNetwork::Place at(float distance) const;
    // The step after an anchor, the first time it is come to after `from`;
    // null: it ends there or never does.
    const Step *after(int anchor, float from) const;
    // The train there, its front so far along. False: it cannot be.
    bool put(JourneyGame &game, float distance) const;

  private:
    void add(const RailNetwork::Edge &edge, bool on);
    void cutStart(float units);
    bool goOn(const RailNetwork &net, int to); // as a train

    std::vector<Step> m_steps;
    float m_length = 0.0f;
    float m_skips = 0.0f; // of its first step
};

class ExpeditionCutscene
{
  public:
    enum class Kind : unsigned char
    {
        None,
        Intro,
        Finale
    };
    enum class Act : unsigned char
    {
        None,
        Days, // the intro's
        Years,
        Alone,
        Lights, // the finale's
        Parade,
        Home
    };
    // Seconds: where each act begins, and the ends.
    static constexpr float kYears = 44.5f, kAlone = 53.2f, kIntro = 89.0f;
    static constexpr float kParade = 25.0f, kHome = 70.0f, kFinale = 90.0f;
    static constexpr float kHold = 0.9f; // a key held this long skips it
    // How far before the broken bridge the train comes to its stand.
    static constexpr float kShort = 62.0f;

    // What the camera must not go through, and what it keeps over. Either may
    // be empty.
    struct World
    {
        std::function<bool(float x, float y, float z)> solid;
        std::function<float(float x, float z)> ground;
    };
    void setWorld(World world)
    {
        m_world = std::move(world);
    }

    // The game from its beginning, on the whole old railway. False: that has
    // no way for it, and then the game is as after skip().
    bool intro(JourneyGame &game, const RailNetwork::Land &land);
    // From where the train is, at the observatory (JourneyGame::finaleDue(), or
    // landmarksDone()).
    bool finale(JourneyGame &game);
    // Is it time for that, whoever has or has not got on? The train is at the
    // observatory, and every region's landmark stop has its rails back.
    static bool landmarksDone(const JourneyGame &game);
    void stop(); // nothing to be seen, and nothing done
    // To its end at once: everything is as if it had been watched.
    void skip(JourneyGame &game);

    // So far into the opening ride at once, as if it had been watched, but for
    // its bells. Only forward.
    void seek(JourneyGame &game, float time);

    // Instead of JourneyGame::advance() while it is playing(). True once: it
    // is over, and the player has the train.
    bool advance(JourneyGame &game, float seconds);
    // The key that skips is down, or not any more.
    void hold(bool down);
    float held() const // 0 to 1: it is skipped
    {
        return m_held / kHold;
    }
    // The player looks round a little (radians); it goes back by itself.
    void lookBy(float yaw, float pitch);

    bool playing() const
    {
        return m_kind != Kind::None;
    }
    Kind kind() const
    {
        return m_kind;
    }
    Act act() const;
    // Its last moment: what is there of a film goes, the player's own comes.
    bool handsOver() const
    {
        return (m_kind == Kind::Intro && m_time > kIntro - 1.3f) ||
               (m_kind == Kind::Finale && m_time > kFinale - 1.3f);
    }
    float time() const // seconds into it
    {
        return m_time;
    }

    struct Camera
    {
        Pnt3f eye = Pnt3f(0.0f, 0.0f, 0.0f), forward = Pnt3f(0.0f, 0.0f, 1.0f);
        float fov = 70.0f;
    };
    const Camera &camera() const
    {
        return m_camera;
    }
    // Once: the train and the camera are somewhere else than a moment ago.
    bool takeCut();

    // For the picture, over JourneyGame's own.
    float hour() const;
    Expedition::Weather weather(const JourneyGame &game) const;
    float shade() const // 0 to 1: how dark it is all over
    {
        return m_shade;
    }
    float title() const; // the game's name, 0 to 1
    // A line under the picture (null: none), and how strong it is.
    const char *subtitle(float &strength) const;
    int cars() const;
    unsigned int seated() const; // TrainModel::setSeated()
    struct Light
    {
        Pnt3f at;
        float size = 1.0f, strength = 1.0f;
    };
    // The lights that run along the rails, and the one that shows the way.
    const std::vector<Light> &lights() const
    {
        return m_lights;
    }
    bool underRock() const // the opening's train is in the tunnel
    {
        return m_kind == Kind::Intro && m_time > 46.0f && m_time < 54.2f;
    }
    // Another train of the old days, on a track beside: the points of its way,
    // kStep apart, and how far along that its front is.
    struct Companion
    {
        static constexpr float kStep = 10.0f;
        const std::vector<Pnt3f> *way = nullptr; // null: there is none
        int cars = 0;
        float along = 0.0f, speed = 0.0f;
    };
    Companion companion() const;
    // The observatory's own light, as it wakes and turns.
    struct Beam
    {
        Pnt3f at;
        float heading = 0.0f, strength = 0.0f;
    };
    const Beam &beam() const
    {
        return m_beam;
    }
    // Where that waits, over the far side of the first broken bridge; `part`
    // of the way over (0 to 1).
    static Pnt3f guide(float part);

    // After each JourneyGame::advance() when none is playing(): a stop where one
    // gets on is over at once, and their instrument comes in. No camera of its
    // own, so it is never true and watching() is 0 (JourneyPlay asks both).
    bool watch(JourneyGame &game, float seconds);
    static float watching()
    {
        return 0.0f;
    }

  private:
    // Over the rails, so far behind the train's front (negative: before it),
    // to the right and up; looking so far to the side and up of the way there.
    struct Shot
    {
        float at; // seconds
        float back, side, up;
        float yaw, pitch;
        float fov;
    };
    // A place for the opening's cameras: by the train (so far behind its front,
    // to its right, over its rails); by the ring (along it from the middle of
    // Glimmer Central, to its right, over it); or anywhere (x, z, y).
    struct Spot
    {
        enum class By : unsigned char
        {
            Train,
            Ring,
            Land
        };
        By by = By::Train;
        float along = 0.0f, side = 0.0f, up = 0.0f;
    };
    // One of its shots, until the next: a camera that goes from one place to
    // another and meanwhile looks from one to another.
    struct Take
    {
        float at; // seconds
        Spot eye, eyeTo, looks, looksTo;
        float fov, fovTo;
    };
    static const std::vector<Take> &introTakes();
    static size_t takeAt(float time);
    static Pnt3f spotAt(const JourneyGame &game, const Spot &spot);
    void film(const JourneyGame &game); // as the take of this moment has it
    static Shot between(const Shot &a, const Shot &b, float t);
    static Shot shotAt(const std::vector<Shot> &shots, float time, float blend);
    void show(const JourneyGame &game, const Shot &shot, float seconds, bool cut);
    void keepOut(const Pnt3f &from, Pnt3f &eye, float seconds, bool cut);
    void steer(JourneyGame &game) const;
    void go(JourneyGame &game, float to, float seconds); // along m_way
    void tickIntro(JourneyGame &game, float seconds);
    void tickFinale(JourneyGame &game, float seconds);
    bool turnAges(JourneyGame &game);
    bool comeHome(JourneyGame &game);
    void endIntro(JourneyGame &game);
    void endFinale(JourneyGame &game);
    void runLights(const RailNetwork &net, int from);
    // A part of the opening's ride: where it is along m_way, each moment of it.
    struct Pace
    {
        float at, speed; // seconds; how fast, as against the rest of it
    };
    void drive(float from, float to, const std::vector<Pace> &paces);
    float driven() const;
    float wayTo(const Pnt3f &at) const; // how far along m_way that is

    World m_world;
    RailNetwork::Land m_land;
    Kind m_kind = Kind::None;
    float m_time = 0.0f, m_held = 0.0f;
    bool m_quiet = false; // seek()
    bool m_down = false, m_cut = false;
    RailWay m_way;
    float m_gone = 0.0f, m_whole = 0.0f; // along it; and to where it ends
    float m_before = 0.0f;               // where it was before it goes home
    std::vector<float> m_table;          // driven(), of the time from m_starts to m_ends
    float m_starts = 0.0f, m_ends = 1.0f;
    bool m_years = false;        // the ages have turned
    bool m_home = false;         // ... and it is back at the station
    unsigned int m_aboard = ~0u; // whose instruments play; ~0: not said yet
    int m_rung = 0;
    float m_shade = 0.0f;
    Camera m_camera;
    float m_reach = 1.0f, m_yaw = 0.0f, m_pitch = 0.0f;
    std::vector<Light> m_lights;
    Beam m_beam;
    // the finale
    float m_hourFrom = 0.0f, m_stopsIn = 0.0f, m_stopsAfter = 0.0f, m_around = 0.0f;
    struct Run
    {
        RailNetwork::Edge edge;
        float a = 0.0f, b = 0.0f; // how far its ends are from where the light begins
    };
    std::vector<Run> m_runs;
    float m_furthest = 0.0f;
    std::vector<int> m_towns; // the stations it goes through: their anchors
    int m_town = -1;
};
