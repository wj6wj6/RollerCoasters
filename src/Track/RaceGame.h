/************************************************************************
     File:        RaceGame.h

     Comment:     Two carts on two lanes of a figure of eight, one key each:
                  held, the cart gets faster; let go, it slows down. Too fast
                  through a bend and it flies off, and is put back after a
                  moment. Three laps. The second cart drives itself until
                  somebody presses its key.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"
#include "RidePath.h"

class RaceGame
{
  public:
    static constexpr int kCarts = 2, kLaps = 3;
    static constexpr float kCount = 3.0f; // seconds before the start

    struct Cart
    {
        float distance = 0.0f, speed = 0.0f;
        float strain = 0.0f;  // 1: as fast as this bend can be taken
        float over = 0.0f;    // seconds it has been more
        float out = -1.0f;    // seconds since it flew off, or -1
        float finish = -1.0f; // when it was done, or -1
        bool held = false, itself = false;
        int crashes = 0;
    };

    RaceGame();
    void start(); // (who joined stays in)
    void hold(int cart, bool down);
    void letGo();
    void advance(float seconds);

    const Cart &cart(int i) const
    {
        return m_carts[i];
    }
    float clock() const // less than 0 before the start
    {
        return m_clock;
    }
    int lap(int cart) const; // from 1
    int winner() const       // or -1
    {
        return m_winner;
    }
    float sinceWon() const
    {
        return m_winner < 0 ? 0.0f : m_clock - m_carts[m_winner].finish;
    }
    int ahead() const;
    // For pictures and checks: the first cart drives itself too.
    void demo()
    {
        m_carts[0].itself = m_carts[1].itself = true;
    }
    bool letGoAt(float distance) const; // are the rails orange there?
    const RidePath &path() const
    {
        return m_path;
    }
    std::vector<TrainModel::Prop> boxes() const;

  private:
    void step(float seconds);
    bool wantsGas(int cart) const;
    GameProps::Frame frame(int cart) const;
    void lay(); // the rails, once

    RidePath m_path;
    Cart m_carts[kCarts];
    float m_clock = -kCount, m_left = 0.0f;
    int m_winner = -1;
    std::vector<TrainModel::Prop> m_rails;
};
