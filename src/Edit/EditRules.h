/************************************************************************
     File:        EditRules.h

     Comment:     What may be done to the track while it is edited, when not
                  everything may: in the track trials (TrialPlay.h) the
                  stations stay where they are and there are only so many
                  points. PointEditor asks before each change (SceneView::
                  rules()); without rules every point may be edited.

*************************************************************************/
#pragma once

#include <string>

#include "Utilities/Pnt3f.H"

class EditRules
{
  public:
    // Is this point shown, and may it be picked and moved?
    virtual bool movable(int point) const = 0;
    // May a new point be put in as number `point`; may this one be taken
    // away? If not, why.
    virtual bool mayInsert(int point, std::string &why) const = 0;
    virtual bool mayRemove(int point, std::string &why) const = 0;
    // The nearest place to `position` a point may be.
    virtual Pnt3f held(const Pnt3f &position) const = 0;
    // Tells the user why something was not done.
    virtual void refused(const std::string &why) = 0;

  protected:
    ~EditRules() = default;
};
