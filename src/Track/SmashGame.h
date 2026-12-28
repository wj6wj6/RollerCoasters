/************************************************************************
     File:        SmashGame.h

     Comment:     Castle Smash: a track that ends in the air, and a castle of
                  blocks behind it. The player sets how high the train
                  starts and lets it go; in the air, one more press blows up
                  its last car. Three trains a castle; what is knocked down
                  counts.

                  The blocks are a small physics of their own: boxes that
                  stand until they are hit or nothing holds them, then fly,
                  push one another, tumble and come to rest. Fixed steps, so
                  the frame rate makes no difference. No OpenGL and no window
                  (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"

class SmashGame
{
  public:
    static constexpr int kCastles = 5, kTrains = 3, kCars = 4;
    static constexpr float kLowest = 30.0f, kHighest = 60.0f; // of the start

    enum class State
    {
        Aiming,
        Rolling, // on the rails
        Flying,  // and what it knocks down
        Done     // no train left, or nothing to knock down
    };

    SmashGame();
    void start(int castle);
    void advance(float seconds);
    void raise(float by); // the start, while aiming
    void release();       // the train; in the air, its last car
    // Where the engine would fly from this start.
    std::vector<Pnt3f> preview() const;
    float pilot() const; // a good start for this train

    State state() const
    {
        return m_state;
    }
    int castle() const
    {
        return m_castle;
    }
    static const char *name(int castle);
    float height() const
    {
        return m_height;
    }
    int trainsLeft() const
    {
        return m_trains;
    }
    float broken() const; // 0 to 1: how much of the castle
    int stars() const;    // 0 to 3
    static float neededFor(int stars);
    bool canBlast() const
    {
        return m_state == State::Flying && !m_blasted;
    }
    float sinceState() const
    {
        return m_inState;
    }
    Pnt3f engineAt() const; // for the camera
    std::vector<TrainModel::Prop> boxes() const;

  private:
    enum class Stuff
    {
        Stone,
        Wood,
        Tnt,
        Gold,
        Car
    };
    struct Block
    {
        Stuff stuff = Stuff::Stone;
        GameProps::Colour colour;
        Pnt3f at, home, speed;
        GameProps::Frame turn; // its axes
        float spin[3] = {0.0f, 0.0f, 0.0f};
        float half = 2.0f, mass = 1.0f;
        float still = 0.0f; // seconds it has lain there
        bool loose = false, gone = false, down = false;
        int car = -1;
    };
    struct Blast
    {
        Pnt3f at;
        float since = 0.0f, size = 1.0f;
    };

    void build();
    void step();
    void fly(Block &block);
    void settle(size_t which);
    void collide(size_t a, size_t b);
    void loosen(Block &block);
    void blast(const Pnt3f &at, float radius, float force);
    float speedAt(float along) const; // from this start, on the rails
    float alongOf(float height) const;
    void next();

    std::vector<Pnt3f> m_rail; // from the top to the lip, one a unit
    std::vector<Block> m_blocks;
    std::vector<Blast> m_blasts;
    State m_state = State::Aiming;
    int m_castle = 0, m_trains = kTrains;
    float m_height = 54.0f, m_along = 0.0f, m_speed = 0.0f;
    float m_seconds = 0.0f, m_inState = 0.0f, m_over = 0.0f;
    bool m_blasted = false;
};
