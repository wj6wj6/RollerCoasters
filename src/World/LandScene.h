/************************************************************************
     File:        LandScene.h

     Comment:     LandWorld's own data, for the files its members are in
                  (LandWorld.cpp, LandMoving.cpp, LandSupports.cpp).

*************************************************************************/
#pragma once

#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include "BlockMesh.h"
#include "LandGrid.h"
#include "LandMesh.h"
#include "LandWorld.h"

namespace Land
{

// The extra lighting data for what OpenGL draws next: glow, no sway, no
// crystal light, full sky light.
void setGlow(float glow);

// The mesh is cut into chunks of kChunk x kChunk columns, each with its
// own meshes (in the island's Arena) and the box round its blocks, so only
// the chunks in view are drawn (the camera's view, the light's in the
// shadow pass, the mirrored one for the water's reflection).
const int kChunk = 16;

struct LandChunk
{
    BlockMesh::Mesh solid, plant;
    BlockMesh::Mesh water; // see-through, drawn last (drawWater)
    BlockMesh::Mesh glass; // the same, kept apart so the water can be drawn as the sea is
    float lo[3], hi[3];
    // the water's own box (hasWater): whether any is in view (waterInView)
    bool hasWater = false;
    float waterLo[3] = {}, waterHi[3] = {};
};

// A chunk the builder has meshed, waiting for its vertex buffers.
struct MeshedChunk
{
    Batches solids, plants, water, glass;
    float lo[3], hi[3];
    bool hasWater = false;
    float waterLo[3] = {}, waterHi[3] = {};
};

// Real fixtures reached by the opening light. Keep their original faces,
// UVs and lighting after Scene::trim releases the grid's plant layers.
struct GardenPlant
{
    float cue, ground;
    int texture;
    std::vector<Vertex> faces;
};

const int kChunksX = (kSizeX + kChunk - 1) / kChunk, kChunksZ = (kSizeZ + kChunk - 1) / kChunk;
const int kChunkCount = kChunksX * kChunksZ;

} // namespace Land

// One of the two islands. The grid and the meshes are made on a thread of
// their own (build()), so the window keeps drawing (the loading screen)
// meanwhile; prepare() turns the meshes into vertex buffers, which only
// the thread that owns the OpenGL context can do.
struct LandWorld::Scene
{
    explicit Scene(Isle which) : isle(which)
    {
    }
    const Isle isle;
    std::atomic<bool> blocksOnly{false}; // beginGrid(): nothing is meshed
    // One chunk of the finished grid; false when it is empty.
    bool meshChunk(int cx, int cz, Land::MeshedChunk &chunk) const;
    Land::Grid grid;
    Land::Extras extras;
    std::map<size_t, Land::GardenPlant> garden;
    std::vector<Land::Vertex> chains;
    void prepareGarden();
    std::atomic<bool> built{false}; // every chunk has its vertex buffers
    // Once built, only the blocks themselves are still looked at (solidAt(),
    // the trestles); the plants, light, water levels and carving went into
    // the meshes, so those layers are let go. Made again (from the save)
    // if the meshes have to be.
    bool trimmed = false;
    std::vector<Land::LandChunk> chunks;
    std::atomic<int> packed{0}; // chunks handed over by takePacked() instead
    BlockMesh::Arena arena;     // the chunks' vertices, in a few large buffers

    // Built: the layers only the meshes needed go (see `trimmed`).
    void trim()
    {
        for (std::vector<unsigned char> *layer :
             {&grid.plant, &grid.sky, &grid.warm, &grid.cool, &grid.carved, &grid.level})
            std::vector<unsigned char>().swap(*layer);
        trimmed = true;
    }

    std::thread worker;
    std::atomic<bool> gridReady{false}; // the grid is complete; the worker no longer writes it
    std::atomic<bool> cancel{false};
    std::atomic<bool> fromSave{false}; // the grid is being read from its save
    std::atomic<int> gridPermille{0};
    std::atomic<int> chunksMeshed{0}; // of kChunkCount
    std::mutex lock;                  // guards meshed and meshingDone
    std::vector<Land::MeshedChunk> meshed;
    bool meshingDone = false;

    ~Scene()
    {
        stop();
    }

    // Stops the worker and throws away what it has not handed over.
    void stop()
    {
        cancel = true;
        if (worker.joinable())
            worker.join();
        cancel = false;
        meshed.clear();
        meshingDone = false;
    }
};

// The trestles as one mesh in a small arena of their own, made again when
// the track changes (drawSupports()).
struct LandWorld::Supports
{
    BlockMesh::Arena arena{1 << 16};
    BlockMesh::Mesh mesh;
    bool built = false;
};
