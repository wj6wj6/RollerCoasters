/************************************************************************
     File:        TwistGame.h

     Comment:     Rail Twist: a board of square pieces of track, turned any
                  way, and a train that has left already. A click turns a
                  piece; the way must be joined up from station to station
                  before the train comes to a gap. Each board is larger in
                  what it asks and quicker than the last; three mistakes end
                  it.

                  No OpenGL and no window (tests/MiniGameCheck.cpp).

*************************************************************************/
#pragma once

#include <vector>

#include "GameProps.h"

class TwistGame
{
  public:
    static constexpr int kWide = 9, kHigh = 6, kHearts = 3;
    static constexpr float kCell = 13.0f;

    enum class State
    {
        Rolling,
        Arrived, // the next board comes by itself
        Crashed, // ... or this one again, laid anew
        Over
    };

    void start(unsigned int seed);
    void advance(float seconds);
    // The piece there; quarter turns to the right, or -1 to the left.
    bool twist(int x, int z, int quarters);
    // Which piece is at a place on the ground; false beside the board.
    static bool pieceAt(const Pnt3f &ground, int &x, int &z);
    void pilot(); // turns one piece that is wrong

    State state() const
    {
        return m_state;
    }
    float sinceState() const
    {
        return m_inState;
    }
    int board() const // from 1
    {
        return m_board;
    }
    int hearts() const
    {
        return m_hearts;
    }
    bool joined() const // all the way to the station
    {
        return m_joined;
    }
    float left() const; // seconds until it comes to a gap
    float seconds() const
    {
        return m_seconds;
    }
    // hoverX, hoverZ: the piece the mouse is on, or -1.
    std::vector<TrainModel::Prop> boxes(int hoverX, int hoverZ) const;

  private:
    // The sides of a piece: 0 right, 1 down, 2 left, 3 up, on the screen.
    enum class Kind
    {
        Straight,
        Curve,
        Cross,
        Rock
    };
    struct Piece
    {
        Kind kind = Kind::Straight;
        int turn = 0;       // quarters to the right
        float shown = 0.0f; // ... as it is seen now
        bool used = false;  // the train has been there: it stays
        bool lit = false;   // joined to the train
        int needed = -1;    // the turn the way that was laid has
    };
    struct Step
    {
        int x = 0, z = 0, in = 2, out = 0;
    };

    int roll(int sides);
    void lay();
    void light();
    static int through(const Piece &piece, int in); // the side it leaves by
    Piece &piece(int x, int z)
    {
        return m_pieces[static_cast<size_t>(z * kWide + x)];
    }
    const Piece &piece(int x, int z) const
    {
        return m_pieces[static_cast<size_t>(z * kWide + x)];
    }
    static bool on(int x, int z)
    {
        return x >= 0 && z >= 0 && x < kWide && z < kHigh;
    }
    float speed() const;
    GameProps::Frame along(float squares) const; // on the steps

    std::vector<Piece> m_pieces;
    std::vector<Step> m_steps; // that the train has taken, or is taking
    State m_state = State::Rolling;
    unsigned int m_random = 1;
    int m_board = 1, m_hearts = kHearts, m_from = 0, m_to = 0, m_ahead = 0;
    float m_wait = 0.0f; // seconds until it leaves
    float m_along = 0.0f, m_seconds = 0.0f, m_inState = 0.0f;
    bool m_joined = false;
};
