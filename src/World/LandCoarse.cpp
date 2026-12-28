/************************************************************************
     File:        LandCoarse.cpp

     Comment:     See LandCoarse.h.

*************************************************************************/
#include "LandCoarse.h"

#include <algorithm>

#include "LandGrid.h"
#include "LandMesh.h"
#include "LandScene.h"
#include "LandTextures.h"
#include "PixelArt.h"

namespace Land
{

void Coarse::build(const Grid &grid, int step)
{
    m_step = step;
    const int blocks[3] = {kSizeX, kSizeY, kSizeZ};
    for (int k = 0; k < 3; ++k)
        m_size[k] = (blocks[k] + step - 1) / step;
    m_cells.assign(static_cast<size_t>(m_size[0]) * static_cast<size_t>(m_size[1]) *
                       static_cast<size_t>(m_size[2]),
                   0);
    int count[BLOCK_COUNT];
    for (int x = 0; x < m_size[0]; ++x)
        for (int z = 0; z < m_size[2]; ++z)
        {
            // What the cell over this one is: the column is filled down, but for
            // an opening as high as a house (under an arch, a giant tree's crown).
            int above = 0;
            const int opening = (std::max)(2, 8 / step);
            int open = 0;
            for (int y = m_size[1] - 1; y >= 0; --y)
            {
                std::fill(count, count + BLOCK_COUNT, 0);
                int filled = 0, looked = 0;
                // (from the top down, so the first of several alike wins: the
                // grass and not the dirt under it)
                int most = 0;
                for (int j = (std::min)(kSizeY, (y + 1) * step) - 1; j >= y * step; --j)
                    for (int a = x * step; a < (std::min)(kSizeX, (x + 1) * step); ++a)
                        for (int c = z * step; c < (std::min)(kSizeZ, (z + 1) * step); ++c)
                        {
                            ++looked;
                            const int b =
                                grid.block[Grid::index(a + kMinBX, j + kMinY, c + kMinBZ)];
                            if (b == AIR)
                                continue;
                            ++filled;
                            // (a pane's picture has holes: a wall of them seen
                            // from afar is the wall round them)
                            if (b == WINDOW || b == DOOR)
                                continue;
                            // what the eye meets is on top: weighted by height
                            count[b] += 1 + 2 * (j - y * step);
                            if (most == 0 || count[b] > count[most])
                                most = b;
                        }
                int cell = 0;
                if (2 * filled >= looked && looked > 0)
                    cell = most;
                else if (above != 0) // under a crown: more of what is there
                    cell = most != 0 ? most : above;
                if (2 * filled >= looked && looked > 0)
                    open = 0;
                else if (cell != 0 && ++open == opening)
                {
                    // (it goes on: what was filled of it is let go of)
                    for (int k = 1; k < opening; ++k)
                        m_cells[(static_cast<size_t>(x) * static_cast<size_t>(m_size[1]) +
                                 static_cast<size_t>(y + k)) *
                                    static_cast<size_t>(m_size[2]) +
                                static_cast<size_t>(z)] = 0;
                    cell = 0;
                    open = 0;
                }
                m_cells[(static_cast<size_t>(x) * static_cast<size_t>(m_size[1]) +
                         static_cast<size_t>(y)) *
                            static_cast<size_t>(m_size[2]) +
                        static_cast<size_t>(z)] = static_cast<unsigned char>(cell);
                above = cell;
            }
        }
}

int Coarse::chunksX() const
{
    return (m_size[0] + kChunk - 1) / kChunk;
}

int Coarse::chunksZ() const
{
    return (m_size[2] + kChunk - 1) / kChunk;
}

bool Coarse::mesh(int cx, int cz, BlockMesh::PackedChunk &out) const
{
    Batches batches(LandTextures::TEXTURE_COUNT);
    const float size = kBlock * static_cast<float>(m_step);
    const float origin[3] = {static_cast<float>(kMinBX) * kBlock,
                             static_cast<float>(kMinY) * kBlock,
                             static_cast<float>(kMinBZ) * kBlock};
    int high = -1;
    const int x1 = (std::min)(m_size[0], (cx + 1) * kChunk);
    const int z1 = (std::min)(m_size[2], (cz + 1) * kChunk);
    for (int x = cx * kChunk; x < x1; ++x)
        for (int z = cz * kChunk; z < z1; ++z)
            for (int y = 0; y < m_size[1]; ++y)
            {
                const int b = at(x, y, z);
                if (b == 0)
                    continue;
                high = (std::max)(high, y);
                const float tint =
                    0.9f +
                    0.1f * static_cast<float>(PixelArt::hash(x * 7 + y, z, 401u) % 100u) / 100.0f;
                const float self = blockGlow(b);
                for (const Face &f : kFaces)
                {
                    if (f.normal[1] < 0 && y == 0)
                        continue;
                    const int nx = x + f.normal[0], nz = z + f.normal[2];
                    const bool border = nx < cx * kChunk || nx >= x1 || nz < cz * kChunk ||
                                        nz >= z1; // (only down to the first hidden one)
                    if (at(nx, y + f.normal[1], nz) != 0 && !(border && at(nx, y + 1, nz) == 0))
                        continue;
                    std::vector<Vertex> &to = batches[static_cast<size_t>(
                        textureOf(b, f.normal[1] > 0 ? 0 : (f.normal[1] < 0 ? 1 : 2)))];
                    for (int c = 0; c < 4; ++c)
                    {
                        Vertex v;
                        const int cell[3] = {x, y, z};
                        for (int k = 0; k < 3; ++k)
                        {
                            v.pos[k] =
                                origin[k] + static_cast<float>(cell[k] + f.corner[c][k]) * size;
                            v.normal[k] = static_cast<float>(f.normal[k]);
                            v.color[k] = tint;
                        }
                        v.uv[0] = f.uv[c][0];
                        v.uv[1] = f.uv[c][1];
                        v.extra[0] = self;
                        v.extra[1] = v.extra[2] = 0.0f;
                        // (a step's foot is a little darker, as the smooth
                        // light of the blocks has it)
                        const bool foot = f.normal[1] == 0 && f.corner[c][1] == 0;
                        v.extra[3] = foot ? 0.8f : 1.0f;
                        v.foliage = isLeafBlock(b) ? 1.0f : 0.0f;
                        to.push_back(v);
                    }
                }
            }
    if (high < 0)
        return false;
    std::vector<unsigned int> numbers(LandTextures::TEXTURE_COUNT);
    for (size_t t = 0; t < numbers.size(); ++t)
        numbers[t] = static_cast<unsigned int>(t);
    out = BlockMesh::PackedChunk();
    out.solid = BlockMesh::pack(batches, numbers, landMaterials());
    out.lo[0] = origin[0] + static_cast<float>(cx * kChunk) * size;
    out.lo[1] = origin[1];
    out.lo[2] = origin[2] + static_cast<float>(cz * kChunk) * size;
    out.hi[0] = origin[0] + static_cast<float>(x1) * size;
    out.hi[1] = origin[1] + static_cast<float>(high + 1) * size;
    out.hi[2] = origin[2] + static_cast<float>(z1) * size;
    return true;
}

} // namespace Land
