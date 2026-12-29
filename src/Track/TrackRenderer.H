/************************************************************************
     File:        TrackRenderer.H

     Comment:     Blocky pixel-art rendering of the rails and sleepers.

                  The look is inspired by voxel games: chunky wooden
                  sleepers and square iron rails, textured with small
                  16x16 textures that are generated procedurally at
                  start-up and sampled with nearest filtering. No
                  external image files are used.

                  There are two of them. A loop is the minecarts' (light)
                  track. A track with two ends (CTrack::open: Light the
                  Archipelago's) is the grand train's: a wide gauge, heavy
                  rails on iron plates and thick sleepers, in ballast on a
                  timber deck; its measures are RailNetwork::Bed, so that one
                  walks on what one sees.

                  Sleepers are placed at equal arc-length intervals using
                  a cumulative arc-length table, so their spacing stays
                  even no matter how the control points are spread.

                  The rails are straight pieces between points along the
                  curve: by default where adaptive subdivision puts them
                  (TrackSampling.h: many in bends, few on straights), or a
                  fixed 48 per control-point segment with it switched off.

                  The sleepers and rails are worked out once into a mesh
                  (TrackMesh) kept in a vertex buffer, and worked out again
                  only when a control point moves or the spline type
                  changes. Every pass of a frame (shadow maps, reflection,
                  the scene) draws the same buffer.
*************************************************************************/
#pragma once

#include <cstdint>
#include <vector>

#include "Track.H"
#include "TrackSampling.h"

namespace EditOverlay
{
class Painter;
}
namespace TexturePack
{
class Pack;
}

// The built-in pictures of the sleepers' wood and the rails' iron: 16 x 16
// RGBA, made the same way every time (TrackRenderer draws them unless a
// texture pack gives its own). No OpenGL.
std::vector<unsigned char> trackWoodPixels();
std::vector<unsigned char> trackIronPixels();
// The heavy track's ballast; no pack gives another.
std::vector<unsigned char> trackGravelPixels();
// Both renderers use the pack's straight rail, falling back to planks
// and an iron block, then to the built-in textures.
void trackPictures(const TexturePack::Pack *pack, std::vector<unsigned char> &wood,
                   std::vector<unsigned char> &iron);

// Build an orthonormal frame (side, up) for a direction of travel.
// The frame keeps "up" close to world +Y, so it is shared by the train,
// the train camera and the track.
void makeTrackFrame(const Pnt3f &forward, Pnt3f &side, Pnt3f &up);

// Dense, closed-loop table that maps arc length back to the spline parameter.
class TrackArcTable
{
  public:
    void build(const CTrack &track, TrackSplineType splineType, int samplesPerSegment);

    float totalLength() const;
    // Spline parameter at the given arc length; wraps around the loop.
    float parameterAtDistance(float distance) const;
    // samples().front() is u = 0 and samples().back() is the end of the loop.
    const std::vector<TrackArcSample> &samples() const
    {
        return m_samples;
    }

  private:
    std::vector<TrackArcSample> m_samples;
};

// One corner of the track mesh, in world coordinates.
struct TrackVertex
{
    float position[3];
    float normal[3];
    float texCoord[2];
};

// The opening uses slices of the existing plank, plate and strip buffers.
// Each range carries both GL vertex and Vulkan triangle-index coordinates.
struct TrackOpening
{
    struct Tie
    {
        float u, sideX, sideZ, x, y, z;
    };
    struct Range
    {
        int vertex, vertices, index, indices;
        bool iron, strip;
        float x, y, z;
        float yaw = 0, size = 1;
        float pivotX = 0, pivotY = 0, pivotZ = 0;
    };
    std::vector<Tie> ties;
    std::vector<float> rails;
    std::vector<Range> ranges(float show) const;
};

// The sleepers and rails of a track as ready-to-draw vertices: first the
// sleepers (GL_QUADS, wood), then on each sleeper an iron tie plate under
// each rail with a spike either side (GL_QUADS, iron), then quad strips of
// equal length for the faces of the two rails (iron), each rail shaped as a
// real one: head, web and foot.
class TrackMesh
{
  public:
    // Work the mesh out again if the control points, the spline type or the
    // way the rails are sampled have changed since the last call; true when
    // it did. adaptive: rails from adaptive subdivision, else a fixed number
    // of points per segment.
    bool update(const CTrack &track, TrackSplineType splineType, bool adaptive = true);

    const std::vector<TrackVertex> &vertices() const
    {
        return m_vertices;
    }
    const TrackOpening &opening() const
    {
        return m_opening;
    }
    int sleeperVertexCount() const
    {
        return m_sleeperVertices;
    }
    // The tie plates and spikes, after the sleepers.
    int plateVertexCount() const
    {
        return m_plateVertices;
    }
    // Vertices in each of the rail strips.
    int railStripVertexCount() const
    {
        return m_railStripVertices;
    }
    // The grand train's track, with its deck and ballast.
    bool heavy() const
    {
        return m_open;
    }
    // Its deck, after the rails, and its ballast after that; none of a light one.
    int deckVertexCount() const
    {
        return m_deckVertices;
    }
    int gravelVertexCount() const
    {
        return m_gravelVertices;
    }
    // twelve faces round each rail's section
    static const int kRailStrips = 24;
    // boxes on each sleeper: a plate and two spikes for each of the two rails
    static const int kPlateBoxes = 6;
    // The points along the centre line the rails are built from.
    const std::vector<TrackArcSample> &railSamples() const
    {
        return m_railSamples;
    }
    // How many the fixed sampling takes for the same track, to compare.
    int uniformSampleCount() const
    {
        return static_cast<int>(m_arcTable.samples().size());
    }
    static const int kUniformSamplesPerSegment = 48;

    // The mesh as triangles, for Vulkan, which has neither GL_QUADS nor
    // GL_QUAD_STRIP: indices into vertices(), each quad split as OpenGL
    // splits it (0 1 2, 0 2 3; a strip's quad i is 2i, 2i+1, 2i+3, 2i+2).
    // The wood's (the sleepers' and the deck's) come first, `woodCount` of them,
    // then the iron's (plates, spikes and rails), then the ballast's, the last
    // gravelIndexCount(). No OpenGL.
    void triangles(std::vector<uint32_t> &indices, int &woodCount) const;

    int gravelIndexCount() const
    {
        return m_gravelVertices / 4 * 6;
    }

  private:
    void build(const CTrack &track, TrackSplineType splineType);

    TrackOpening m_opening;
    TrackArcTable m_arcTable;
    std::vector<TrackArcSample> m_railSamples;
    bool m_adaptive = true;
    bool m_open = false;
    std::vector<TrackVertex> m_vertices;
    int m_sleeperVertices = 0;
    int m_plateVertices = 0;
    int m_railStripVertices = 0;
    int m_deckVertices = 0, m_gravelVertices = 0;
    // what the mesh was worked out from
    bool m_built = false;
    std::vector<Pnt3f> m_points;
    TrackSplineType m_splineType = TRACK_SPLINE_LINEAR;
};

class TrackRenderer
{
  public:
    TrackRenderer();

    // Forget the texture and buffer names. Call this when the GL context was
    // recreated, because the old ones no longer exist in the new context.
    void releaseResources();

    // The pictures for the sleepers and the rails: RGBA, square, a power of
    // two on a side (a texture pack's planks and iron), or empty for the
    // built-in ones. Takes effect at the next draw().
    void setPictures(std::vector<unsigned char> wood, std::vector<unsigned char> iron);

    // Draw sleepers and rails. With doingShadows the caller has already set
    // the shadow colour, so nothing is coloured or textured here. adaptive:
    // see TrackMesh::update().
    void draw(const CTrack &track, TrackSplineType splineType, bool doingShadows,
              bool adaptive = true, float show = -1);

    // The points the rails are built from, for showing how the track was
    // subdivided: a line along them, a rib across the rails at each and a
    // dot on each, over everything (EditOverlay.h: both renderers draw
    // them with the interface). Works the mesh out as draw() does.
    void paintSamples(const CTrack &track, TrackSplineType splineType, bool adaptive,
                      EditOverlay::Painter &painter);

    // Points the rails are built from now, and with the fixed sampling.
    int railSampleCount() const
    {
        return static_cast<int>(m_mesh.railSamples().size());
    }
    int uniformSampleCount() const
    {
        return m_mesh.uniformSampleCount();
    }

  private:
    void ensureTextures();
    // Bind the vertex arrays to the mesh (in its buffer when the card has
    // buffers); false when there is nothing to draw.
    bool bindMesh();

    TrackMesh m_mesh;
    unsigned int m_buffer = 0; // vertex buffer holding m_mesh
    bool m_bufferStale = true; // m_mesh changed since it was uploaded
    unsigned int m_woodTexture;
    unsigned int m_ironTexture;
    unsigned int m_gravelTexture;
    std::vector<unsigned char> m_woodPicture, m_ironPicture; // empty: built in
    bool m_picturesChanged = false;
};
