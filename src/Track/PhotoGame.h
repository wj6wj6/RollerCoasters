/************************************************************************
     File:        PhotoGame.h

     Comment:     Pictures from the train: animals, balloons, a whale and a
                  dragon are to be photographed on one ride round the island.
                  A picture is worth more the larger its subject is and the
                  nearer to the middle; the album keeps the best one of each
                  kind, and their points add up. Nothing can be lost.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "GameProps.h"
#include "RidePath.h"

class PhotoGame
{
  public:
    static constexpr int kFilm = 24;

    // What the album has a page for, and what one is worth at its best.
    struct Kind
    {
        const char *name;
        int worth;
    };
    static const std::vector<Kind> &kinds();

    // Something to photograph: a kind of the album, a ball round it.
    struct Subject
    {
        int kind = 0;
        Pnt3f at;
        float radius = 2.0f;
    };
    struct Eye
    {
        Pnt3f at, forward;
        float fieldOfView = 70.0f; // degrees, from the top to the bottom
    };
    struct Shot
    {
        int kind = -1; // nothing in it
        int points = 0, stars = 0;
        bool first = false, better = false;
        float size = 0.0f, middle = 0.0f; // 0 to 1
    };
    using Solid = std::function<bool(const Pnt3f &)>;

    // seaLevel: where the whale comes up; from: along the path.
    void start(const RidePath &path, float from, float seaLevel, const Solid &solid);
    void advance(float seconds, const RidePath &path, const Solid &solid);
    // subjects: what is on the island; the game's own are added to them.
    Shot take(const Eye &eye, const std::vector<Subject> &subjects, const Solid &solid);
    // What a picture taken now would be (nothing is used up).
    Shot judge(const Eye &eye, const std::vector<Subject> &subjects, const Solid &solid) const;

    bool over() const
    {
        return m_over;
    }
    void finish()
    {
        m_over = true;
    }
    float distance() const
    {
        return m_distance;
    }
    float part() const // of the ride done, 0 to 1
    {
        return m_part;
    }
    float seconds() const
    {
        return m_seconds;
    }
    int film() const
    {
        return m_film;
    }
    int found() const;
    int score() const;
    int best(int kind) const
    {
        return m_best[static_cast<size_t>(kind)];
    }
    int stars(int kind) const
    {
        return m_stars[static_cast<size_t>(kind)];
    }
    const Shot &last() const
    {
        return m_last;
    }
    float sinceLast() const
    {
        return m_seconds - m_lastAt;
    }
    std::vector<Subject> own() const; // the whale and the dragon now
    std::vector<TrainModel::Prop> boxes() const;

  private:
    struct Whale
    {
        Pnt3f at;
        float along = 0.0f, yaw = 0.0f, since = -1.0f; // seconds of its leap
    };
    GameProps::Frame whaleFrame(const Whale &whale) const;

    bool m_over = true;
    float m_seconds = 0.0f, m_distance = 0.0f, m_from = 0.0f, m_part = 0.0f, m_sea = 0.0f;
    int m_film = 0;
    std::vector<int> m_best = std::vector<int>(kinds().size(), 0);
    std::vector<int> m_stars = std::vector<int>(kinds().size(), 0);
    Shot m_last;
    float m_lastAt = -10.0f;
    std::vector<Whale> m_whales;
    GameProps::Frame m_dragon;
};
