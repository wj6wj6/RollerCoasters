/************************************************************************
     File:        LandCoarse.h

     Comment:     An island made simpler, for seeing it from far away
                  (Archipelago): its blocks gathered into cells 2, 4 or more
                  blocks on a side, a cell there when at least half of it is
                  ground, trees or buildings, and everything under it filled
                  (no caves, but great openings stay). Drawn at twice the distance, a
                  cell twice as large looks as large as a block, for a quarter
                  of the faces or fewer. No OpenGL here.

*************************************************************************/
#pragma once

#include <vector>

#include "BlockMesh.h"

namespace Land
{

struct Grid;

class Coarse
{
  public:
    // Works the cells out from the blocks (each layer of a grid of 325 x 93
    // x 325 looked at once: tens of milliseconds, for a loading thread).
    // step: blocks on a cell's side, a power of two.
    void build(const Grid &grid, int step);

    // The faces of the chunk (cx, cz) counted from 0, kChunk cells wide:
    // kChunk x step blocks. The faces along the chunk's border are drawn
    // though the chunk beside it hides them, since that one may be shown at
    // another step, whose blocks leave gaps there. False when it is empty.
    bool mesh(int cx, int cz, BlockMesh::PackedChunk &out) const;
    int chunksX() const;
    int chunksZ() const;
    int step() const
    {
        return m_step;
    }

  private:
    int at(int x, int y, int z) const
    {
        return x < 0 || z < 0 || x >= m_size[0] || z >= m_size[2] || y >= m_size[1]
                   ? 0
                   : m_cells[(static_cast<size_t>(x) * static_cast<size_t>(m_size[1]) +
                              static_cast<size_t>(y)) *
                                 static_cast<size_t>(m_size[2]) +
                             static_cast<size_t>(z)];
    }
    int m_step = 2;
    int m_size[3] = {};
    std::vector<unsigned char> m_cells; // a block of the cell, 0 for none
};

} // namespace Land
