/************************************************************************
     File:        CallBacks.H

     Author:     
                  Michael Gleicher, gleicher@cs.wisc.edu
     Modifier
                  Yu-Chi Lai, yu-chi@cs.wisc.edu
     
     Comment:     The actions of the menu's buttons and the hotbar
                  (GameMenu.cpp): editing the track, loading and saving
                  it, the demo ride and the texture packs. Problems are
                  shown on the menu's notice screen (GameMenu::notify).

*************************************************************************/
#pragma once

#include <cstddef>
#include <string>

class CTrack;
class TrainWindow;

// Reset the track to its starting points, for editing one's own
void resetCB(TrainWindow *tw);

// Add Point: the next click on the track puts a new point there
void addPointCB(TrainWindow *tw);
// Delete the selected point (or the last one)
void deletePointCB(TrainWindow *tw);

// Step the train forward or back
void forwCB(TrainWindow *tw);
void backCB(TrainWindow *tw);

// Load and save the control points: TrackFiles\ beside the program, and a
// file there. False, with the reason in `error`, when it cannot be read or
// written; a failed load leaves the track as it was.
std::string trackFolder();
bool loadTrack(TrainWindow *tw, const std::string &path, std::string &error);
bool saveTrack(TrainWindow *tw, const std::string &path, std::string &error);

// Load the demo ride over the island and under the sea (see OceanWorld), ready to ride
bool onGrandTour(const TrainWindow &tw);
void grandTourCB(TrainWindow *tw);
void putGrandTour(TrainWindow &window); // only that ride and its world
bool hasOwnTrack(const CTrack &track);  // neither the starter's nor the Grand Tour's

// The worlds of the title's Select World: the scenery island with its Grand
// Tour ride, or level grass with the starter track. A track of one's own is
// kept and taken along; only a world's own track is swapped for the other's.
void playIsland(TrainWindow *tw);
void playFlat(TrainWindow *tw);

// Texture packs: use the one at this place in TrainWindow::texturePackPaths
// (0 is built in), or show the folder beside the program where downloaded
// packs go, as a block game's "Open Pack Folder" does.
void useTexturePack(TrainWindow *tw, std::size_t index);
void openTexturePackFolder(TrainWindow *tw);
// A pack dropped on the window (a .zip or a folder): copied into that folder
// and listed, as a block game adds dropped packs. False, with the reason in
// `error`, when it is not a pack or could not be copied; `name` is what it
// is listed as.
bool addTexturePack(TrainWindow *tw, const std::string &path, std::string &name,
                    std::string &error);

// Roll the selected control point about the x or z axis, one way or the other
void rpxCB(TrainWindow *tw);
void rmxCB(TrainWindow *tw);
void rpzCB(TrainWindow *tw);
void rmzCB(TrainWindow *tw);
