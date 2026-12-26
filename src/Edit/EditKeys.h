/************************************************************************
     File:        EditKeys.h

     Comment:     Which control point editing command a key press is, for
                  PointEditor::editKey(). Kept apart from the view so the
                  key map can be tested without a window
                  (tests/EditKeysCheck.cpp). The keys come from KeyBinds.h
                  (Options > Controls); the defaults are below.

                  The Fly camera owns W / A / S / D, Space, Shift, Ctrl,
                  E / Q, F, Home and the arrow keys, so in Fly the editing
                  commands avoid them:

                                      World / Top        Fly
                    move (grab)       G                  G
                    tilt              R                  R
                    add a point       Shift + D          Alt + D
                    remove            Delete or X        Delete
                    undo              Ctrl + Z           Ctrl + Z
                    redo              Ctrl + Y or        Ctrl + Y or
                                      Ctrl + Shift + Z   Ctrl + Shift + Z
                    cameras           numpad 1 / 7 / 0   numpad 1 / 7 / 0
                    Edit on / off     F4                 F4
                    select (as the    C                  C
                    middle button)

                  In Fly, Shift + D would sink and slide the camera and
                  Ctrl + D would fly right faster, so adding takes Alt,
                  which Fly does not use; X is dropped so a stray press
                  while flying cannot delete a point.

*************************************************************************/
#pragma once

class KeyBinds;

namespace EditKeys
{
enum Action
{
    NONE = 0,
    CAMERA_WORLD,
    CAMERA_TOP,
    CAMERA_TRAIN,
    TOGGLE_EDIT,
    UNDO,
    REDO,
    GRAB,
    TILT,
    ADD_POINT,
    PICK_POINT,
    REMOVE
};

// key: InputEvent::key (a Key:: code or a lower case letter); state: the Mod::
// bits (Utilities/Input.H); fly: the Fly camera is on. In Fly, adding and
// removing take the Fly camera's own keys (KeyBinds' FlyAddPoint and
// FlyRemovePoint).
Action forKey(const KeyBinds &keys, int key, int state, bool fly);
} // namespace EditKeys
