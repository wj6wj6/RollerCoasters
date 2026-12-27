/************************************************************************
     File:        ParkGame.h

     Comment:     A small park round one coaster. The train goes as fast as
                  the track's hills make it; from that (speed, drops, time
                  without weight, length) and from what stands near the track
                  comes how exciting the ride is. Guests queue for an
                  exciting ride and pay more for it, say what they missed,
                  and the coins buy track, decoration and more seats. The
                  park has one to five stars, and more to buy with each.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "GameProps.h"
#include "RidePath.h"

class ParkGame
{
  public:
    static constexpr int kStars = 5;

    struct Rating
    {
        float topSpeed = 0.0f, drop = 0.0f, air = 0.0f, side = 0.0f, length = 0.0f;
        int scenery = 0;
        float excitement = 0.0f; // 0 to 10
    };
    // What can be bought: the first ones change the track, the next are put
    // on the ground.
    enum class Buy
    {
        Hill,
        Taller,
        Longer,
        Seats,
        Tree,
        Flowers,
        Lamp,
        Stall,
        Fountain,
        Wheel,
        Count
    };
    struct Offer
    {
        const char *name;
        int price;
        int stars; // the park needs
    };
    static const Offer &offer(Buy what);
    static bool placed(Buy what) // on the ground, where one clicks
    {
        return what >= Buy::Tree;
    }

    struct Item
    {
        GameProps::Thing thing;
        Pnt3f at;
        float turn = 0.0f; // degrees
    };

    // The track a new park opens with.
    static std::vector<ControlPoint> firstTrack();
    void start(const CTrack &track);
    // The track may have been changed by hand since.
    void look(const CTrack &track);
    void advance(float seconds);

    bool canBuy(Buy what, std::string &why) const;
    // Changes the track (Hill, Taller, Longer) or the train; false when it
    // cannot be had.
    bool buy(Buy what, CTrack &track);
    bool fits(const Pnt3f &at) const;
    bool place(Buy what, const Pnt3f &at);

    float seconds() const
    {
        return m_seconds;
    }
    const Rating &rating() const
    {
        return m_rating;
    }
    int coins() const
    {
        return m_coins;
    }
    int guests() const // carried so far
    {
        return m_guests;
    }
    int waiting() const
    {
        return static_cast<int>(m_waiting);
    }
    int seats() const
    {
        return m_seats;
    }
    int stars() const
    {
        return m_stars;
    }
    // What the next star asks: guests and excitement (0, 0 at the last).
    void nextStar(int &guests, float &excitement) const;
    float sinceStar() const
    {
        return m_seconds - m_starAt;
    }
    // What the last guest said, and how long ago.
    const std::string &said() const
    {
        return m_said;
    }
    float sinceSaid() const
    {
        return m_seconds - m_saidAt;
    }
    int lastPaid() const
    {
        return m_paid;
    }
    float speed() const
    {
        return m_speed;
    }
    bool boarding() const
    {
        return m_stop > 0.0f;
    }
    float trainParameter() const
    {
        return m_path.parameter(m_distance);
    }
    const RidePath &path() const
    {
        return m_path;
    }
    const std::vector<Item> &items() const
    {
        return m_items;
    }
    // ghost: something about to be put down there, or null.
    std::vector<TrainModel::Prop> boxes(const Item *ghost, float trainLength) const;

  private:
    static bool change(Buy what, std::vector<ControlPoint> &points);
    void rate();
    void arrive();
    float speedAt(float distance) const;

    RidePath m_path;
    std::vector<Pnt3f> m_points; // the track m_path was made of
    std::vector<float> m_speeds; // along the path, a unit apart
    std::vector<Item> m_items;
    Rating m_rating;
    int m_coins = 220, m_guests = 0, m_seats = 5, m_aboard = 0, m_stars = 1, m_paid = 0;
    float m_waiting = 6.0f, m_seconds = 0.0f, m_distance = 0.0f, m_speed = 0.0f, m_stop = 2.0f;
    float m_starAt = -100.0f, m_saidAt = -100.0f;
    std::string m_said;
    int m_talk = 0;
};
