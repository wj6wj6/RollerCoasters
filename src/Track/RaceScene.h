/************************************************************************
     File:        RaceScene.h

     Comment:     What Coaster Race puts into the scene, as boxes
                  (GameProps): the rails of a course, finely where the eye is
                  and in brief far away, orange where to let go and green
                  after it; its posts down to whatever is under them; the
                  start; what stands and flies round it; the carts, the ghost
                  and the winners.

                  No OpenGL and no window.

*************************************************************************/
#pragma once

#include <functional>
#include <vector>

#include "GameProps.h"
#include "RaceGame.h"

class RaceScene
{
  public:
    using Prop = GameProps::Prop;
    using Solid = std::function<bool(const Pnt3f &)>; // is there a block?

    void build(const RaceTrack &track, int carts, const Solid &solid);

    struct View
    {
        Pnt3f eye, forward;
        int hide = -1;                             // whose rider the eye is
        const std::vector<float> *ghost = nullptr; // a way to show, if any
        float time = 0.0f;                         // for what moves by itself
    };
    std::vector<Prop> boxes(const RaceGame &game, const View &view) const;

    // The first three on their steps at the line, and where to see them from.
    void podium(std::vector<Prop> &out, const RaceTrack &track, const int (&carts)[3],
                float time) const;
    static GameProps::Colour body(int cart);

  private:
    struct Group // things near each other, drawn while the eye is near enough
    {
        Pnt3f at;
        float reach = 200.0f; // units from it
        std::vector<Prop> boxes;
    };
    void lay(const RaceTrack &track);
    void raise(const RaceTrack &track, const Solid &solid);
    void furnish(const RaceTrack &track, const Solid &solid);
    void moving(std::vector<Prop> &out, const RaceTrack &track, const View &view) const;
    void cart(std::vector<Prop> &out, const RaceGame &game, int which, float time,
              bool rider) const;

    std::vector<Group> m_near, m_far; // the same rails, finely and in brief
    std::vector<Group> m_things;
    float m_half = 6.5f; // the middle of the track to its edge
};
