/************************************************************************
     File:        ExpeditionCutscene.h

     Comment:     What of the expedition of Light the Archipelago is only
                  watched (docs/expedition-design.md, 3.2, 3.4 and 3.7), all of
                  it from the train and in the world as it is:

                  * the opening ride, about three minutes: a full train
                    through the old days (Days); hills and a tunnel in which
                    the seats empty and the years go by (Years); and one
                    engine alone in the rain before a broken bridge (Alone),
                    where the player goes on without a cut;
                  * a reunion, while JourneyGame has someone get on: how they
                    come over, and a light that runs home from there over the
                    rails (watch());
                  * the finale, a minute and a half, once the five of them
                    come to the observatory: its light runs over all the
                    player's rails (Lights), a ride past every town (Parade),
                    and home to Glimmer Central (Home).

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
    static constexpr float kYears = 130.0f, kAlone = 160.0f, kIntro = 185.0f;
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
    // From where the train is (JourneyGame::finaleDue()).
    bool finale(JourneyGame &game);
    void stop(); // nothing to be seen, and nothing done
    // To its end at once: everything is as if it had been watched.
    void skip(JourneyGame &game);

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

    // A reunion, after each JourneyGame::advance(): the camera and the light
    // while someone gets on, and the instrument they bring. True while there
    // is one.
    bool watch(JourneyGame &game, float seconds);
    // How much of that camera there is, 0 to 1.
    float watching() const
    {
        return m_watching;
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
    static const std::vector<Shot> &introShots();
    static Shot between(const Shot &a, const Shot &b, float t);
    static Shot shotAt(const std::vector<Shot> &shots, float time, float blend);
    void show(const JourneyGame &game, const Shot &shot, float seconds, bool cut);
    void keepOut(const Pnt3f &from, Pnt3f &eye, float seconds, bool cut);
    void steer(JourneyGame &game) const;
    void go(JourneyGame &game, float to, float seconds); // along m_way
    void tickIntro(JourneyGame &game, float seconds);
    void tickFinale(JourneyGame &game, float seconds);
    bool turnAges(JourneyGame &game);
    void endIntro(JourneyGame &game);
    void endFinale(JourneyGame &game);
    bool clear(const Pnt3f &from, const Pnt3f &to) const;
    void runLights(const RailNetwork &net, int from);
    float driven(float time) const; // of the intro's way, 0 to 1

    World m_world;
    RailNetwork::Land m_land;
    Kind m_kind = Kind::None;
    float m_time = 0.0f, m_held = 0.0f;
    bool m_down = false, m_cut = false;
    RailWay m_way;
    float m_gone = 0.0f, m_whole = 0.0f; // along it; and to where it ends
    float m_before = 0.0f;               // gone before this way began
    float m_tunnel = 0.0f;               // where the tunnel begins, along all of it
    bool m_years = false;                // the ages have turned
    unsigned int m_aboard = ~0u;         // whose instruments play; ~0: not said yet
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
    std::vector<int> m_towns; // the stops it goes past
    int m_town = -1;
    // a reunion
    int m_met = -1;
    size_t m_stands = 0;   // where the camera does then, one of kStands
    bool m_roofed = false; // no way up from there
    float m_watching = 0.0f;
};
