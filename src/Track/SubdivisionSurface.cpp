/************************************************************************
     File:        SubdivisionSurface.cpp

     Comment:     See SubdivisionSurface.h.

*************************************************************************/
#include "SubdivisionSurface.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>

namespace
{
using SubdivisionSurface::Face;
using SubdivisionSurface::Mesh;
using SubdivisionSurface::Point;

// An edge with this sharpness (the rim of an open mesh) never gets smooth.
const float kForever = std::numeric_limits<float>::infinity();

struct Edge
{
    int a = 0, b = 0; // its ends, a < b
    int faces = 0;    // how many it has, and their middles added up
    Point middles = {};
    float sharpness = 0.0f;
};

struct Edges
{
    std::vector<Edge> list;
    std::vector<std::array<int, 4>> ofFace; // edge k runs from corner k to k + 1
};

uint64_t edgeKey(int a, int b)
{
    const uint32_t low = static_cast<uint32_t>((std::min)(a, b));
    const uint32_t high = static_cast<uint32_t>((std::max)(a, b));
    return (static_cast<uint64_t>(high) << 32) | low;
}

void add(Point &to, const Point &p, float times = 1.0f)
{
    for (size_t k = 0; k < 3; ++k)
        to[k] += p[k] * times;
}

Point scaled(const Point &p, float by)
{
    return {p[0] * by, p[1] * by, p[2] * by};
}

// `sharp` where t is 1, `smooth` where it is 0.
Point blend(const Point &smooth, const Point &sharp, float t)
{
    Point p = scaled(smooth, 1.0f - t);
    add(p, sharp, t);
    return p;
}

Point middleOf(const Mesh &mesh, const Face &face)
{
    Point middle = {};
    for (int corner : face.corner)
        add(middle, mesh.points[static_cast<size_t>(corner)], 0.25f);
    return middle;
}

Edges edgesOf(const Mesh &mesh)
{
    Edges edges;
    std::unordered_map<uint64_t, int> known;
    known.reserve(mesh.faces.size() * 3);
    edges.ofFace.reserve(mesh.faces.size());
    for (const Face &face : mesh.faces)
    {
        const Point middle = middleOf(mesh, face);
        std::array<int, 4> mine = {};
        for (size_t k = 0; k < 4; ++k)
        {
            const int from = face.corner[k], to = face.corner[(k + 1) % 4];
            const auto found =
                known.emplace(edgeKey(from, to), static_cast<int>(edges.list.size()));
            if (found.second)
            {
                Edge edge;
                edge.a = (std::min)(from, to);
                edge.b = (std::max)(from, to);
                edges.list.push_back(edge);
            }
            mine[k] = found.first->second;
            Edge &edge = edges.list[static_cast<size_t>(mine[k])];
            ++edge.faces;
            add(edge.middles, middle);
        }
        edges.ofFace.push_back(mine);
    }
    for (const SubdivisionSurface::Crease &crease : mesh.creases)
    {
        const auto found = known.find(edgeKey(crease.a, crease.b));
        if (found != known.end())
            edges.list[static_cast<size_t>(found->second)].sharpness =
                (std::max)(crease.sharpness, 0.0f);
    }
    for (Edge &edge : edges.list)
        if (edge.faces == 1)
            edge.sharpness = kForever;
    return edges;
}

// What is round a vertex, added up over its faces and edges.
struct Around
{
    int faces = 0, edges = 0;
    Point faceMiddles = {}, edgeMiddles = {};
    int creases = 0;
    Point creaseEnds = {}; // the other ends of its creases
    float sharpness = 0.0f;
};

Mesh subdivideOnce(const Mesh &cage)
{
    const Edges edges = edgesOf(cage);
    const size_t points = cage.points.size(), faces = cage.faces.size();
    Mesh out;
    // the old vertices first, then a point for each face, then for each edge
    out.points.reserve(points + faces + edges.list.size());
    out.points = cage.points;

    std::vector<Around> around(points);
    for (const Face &face : cage.faces)
    {
        const Point middle = middleOf(cage, face);
        out.points.push_back(middle);
        for (int corner : face.corner)
        {
            Around &v = around[static_cast<size_t>(corner)];
            ++v.faces;
            add(v.faceMiddles, middle);
        }
    }
    for (const Edge &edge : edges.list)
    {
        const Point &a = cage.points[static_cast<size_t>(edge.a)];
        const Point &b = cage.points[static_cast<size_t>(edge.b)];
        Point ends = a;
        add(ends, b);
        const Point middle = scaled(ends, 0.5f);
        Point smooth = ends;
        add(smooth, edge.middles);
        smooth = scaled(smooth, 1.0f / static_cast<float>(2 + edge.faces));
        out.points.push_back(blend(smooth, middle, (std::min)(edge.sharpness, 1.0f)));
        for (int end = 0; end < 2; ++end)
        {
            Around &v = around[static_cast<size_t>(end == 0 ? edge.a : edge.b)];
            ++v.edges;
            add(v.edgeMiddles, middle);
            if (edge.sharpness > 0.0f)
            {
                ++v.creases;
                add(v.creaseEnds, end == 0 ? b : a);
                v.sharpness += edge.sharpness;
            }
        }
    }
    for (size_t i = 0; i < points; ++i)
    {
        const Around &v = around[i];
        if (v.faces == 0)
            continue;
        const Point &p = cage.points[i];
        const float n = static_cast<float>(v.faces);
        Point smooth = scaled(v.faceMiddles, 1.0f / (n * n));
        add(smooth, v.edgeMiddles, 2.0f / (n * static_cast<float>(v.edges)));
        add(smooth, p, (n - 3.0f) / n);
        if (v.creases < 2)
        {
            out.points[i] = smooth; // (one crease alone just ends here)
            continue;
        }
        Point sharp = p; // a corner
        if (v.creases == 2)
        {
            sharp = scaled(p, 0.75f);
            add(sharp, v.creaseEnds, 0.125f);
        }
        const float sharpness = v.sharpness / static_cast<float>(v.creases);
        out.points[i] = blend(smooth, sharp, (std::min)(sharpness, 1.0f));
    }

    const auto facePoint = [&](size_t f) { return static_cast<int>(points + f); };
    const auto edgePoint = [&](int e) { return static_cast<int>(points + faces) + e; };
    out.faces.reserve(faces * 4);
    for (size_t f = 0; f < faces; ++f)
    {
        const Face &face = cage.faces[f];
        std::array<std::array<float, 2>, 4> halfway = {}; // the picture at the edges' middles
        std::array<float, 2> centre = {};                 // and at the face's
        for (size_t k = 0; k < 4; ++k)
            for (size_t i = 0; i < 2; ++i)
            {
                halfway[k][i] = 0.5f * (face.uv[k][i] + face.uv[(k + 1) % 4][i]);
                centre[i] += 0.25f * face.uv[k][i];
            }
        // each corner keeps its place in the face cut from it, so the
        // quads' first triangles run the same way as the cage's
        for (size_t k = 0; k < 4; ++k)
        {
            const size_t next = (k + 1) % 4, over = (k + 2) % 4, before = (k + 3) % 4;
            Face part;
            part.tag = face.tag;
            part.corner[k] = face.corner[k];
            part.uv[k] = face.uv[k];
            part.corner[next] = edgePoint(edges.ofFace[f][k]);
            part.uv[next] = halfway[k];
            part.corner[over] = facePoint(f);
            part.uv[over] = centre;
            part.corner[before] = edgePoint(edges.ofFace[f][before]);
            part.uv[before] = halfway[before];
            out.faces.push_back(part);
        }
    }
    // a crease goes on in its two halves, one step less sharp (the rims
    // are found again by themselves)
    for (size_t e = 0; e < edges.list.size(); ++e)
    {
        const Edge &edge = edges.list[e];
        if (edge.faces == 1 || edge.sharpness <= 1.0f)
            continue;
        const int middle = edgePoint(static_cast<int>(e));
        out.creases.push_back({edge.a, middle, edge.sharpness - 1.0f});
        out.creases.push_back({middle, edge.b, edge.sharpness - 1.0f});
    }
    return out;
}

// The normal times twice the area: half the cross product of the diagonals
// is the area, so big faces count more.
Point faceNormal(const Mesh &mesh, const Face &face)
{
    const Point &a = mesh.points[static_cast<size_t>(face.corner[0])];
    const Point &b = mesh.points[static_cast<size_t>(face.corner[1])];
    const Point &c = mesh.points[static_cast<size_t>(face.corner[2])];
    const Point &d = mesh.points[static_cast<size_t>(face.corner[3])];
    const Point u = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const Point v = {d[0] - b[0], d[1] - b[1], d[2] - b[2]};
    return {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
}
} // namespace

SubdivisionSurface::Mesh SubdivisionSurface::subdivide(const Mesh &cage, int times)
{
    Mesh mesh = cage;
    for (int step = 0; step < times; ++step)
        mesh = subdivideOnce(mesh);
    return mesh;
}

std::vector<std::array<SubdivisionSurface::Point, 4>> SubdivisionSurface::normals(const Mesh &mesh)
{
    const Edges edges = edgesOf(mesh);
    // Every corner of every face is one item; two of the same vertex are
    // joined where their faces share an edge that is not a crease, and
    // joined ones add up their faces' normals.
    std::vector<int> parent(mesh.faces.size() * 4);
    for (size_t i = 0; i < parent.size(); ++i)
        parent[i] = static_cast<int>(i);
    const auto root = [&parent](int i) {
        while (parent[static_cast<size_t>(i)] != i)
        {
            int &up = parent[static_cast<size_t>(i)];
            up = parent[static_cast<size_t>(up)];
            i = up;
        }
        return i;
    };
    // the corners at each edge's ends, of the first face that has it
    std::vector<std::array<int, 2>> first(edges.list.size(), {-1, -1});
    for (size_t f = 0; f < mesh.faces.size(); ++f)
        for (size_t k = 0; k < 4; ++k)
        {
            const int e = edges.ofFace[f][k];
            const Edge &edge = edges.list[static_cast<size_t>(e)];
            if (edge.sharpness > 0.0f)
                continue;
            const int here = static_cast<int>(f * 4 + k);
            const int there = static_cast<int>(f * 4 + (k + 1) % 4);
            const bool forward = mesh.faces[f].corner[k] == edge.a;
            const std::array<int, 2> ends = {forward ? here : there, forward ? there : here};
            std::array<int, 2> &other = first[static_cast<size_t>(e)];
            if (other[0] < 0)
            {
                other = ends;
                continue;
            }
            for (size_t end = 0; end < 2; ++end)
                parent[static_cast<size_t>(root(ends[end]))] = root(other[end]);
        }
    std::vector<Point> sums(parent.size(), Point{});
    for (size_t f = 0; f < mesh.faces.size(); ++f)
    {
        const Point normal = faceNormal(mesh, mesh.faces[f]);
        for (size_t k = 0; k < 4; ++k)
            add(sums[static_cast<size_t>(root(static_cast<int>(f * 4 + k)))], normal);
    }
    std::vector<std::array<Point, 4>> out(mesh.faces.size());
    for (size_t f = 0; f < mesh.faces.size(); ++f)
        for (size_t k = 0; k < 4; ++k)
        {
            const Point &sum = sums[static_cast<size_t>(root(static_cast<int>(f * 4 + k)))];
            const float length = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
            out[f][k] = length > 0.0f ? scaled(sum, 1.0f / length) : Point{0.0f, 1.0f, 0.0f};
        }
    return out;
}

void SubdivisionSurface::bounds(const Mesh &mesh, Point &low, Point &high)
{
    low = high = mesh.points.empty() ? Point{} : mesh.points[0];
    for (const Point &p : mesh.points)
        for (size_t k = 0; k < 3; ++k)
        {
            low[k] = (std::min)(low[k], p[k]);
            high[k] = (std::max)(high[k], p[k]);
        }
}

void SubdivisionSurface::fit(Mesh &mesh, const Point &low, const Point &high)
{
    Point from, to;
    bounds(mesh, from, to);
    for (Point &p : mesh.points)
        for (size_t k = 0; k < 3; ++k)
        {
            const float size = to[k] - from[k];
            const float t = size > 0.0f ? (p[k] - from[k]) / size : 0.5f;
            p[k] = low[k] + (high[k] - low[k]) * t;
        }
}

SubdivisionSurface::Mesh SubdivisionSurface::cellCage(
    const std::vector<float> &x, const std::vector<float> &y, const std::vector<float> &z,
    const std::function<bool(int, int, int)> &filled)
{
    const int nx = static_cast<int>(x.size()), ny = static_cast<int>(y.size()),
              nz = static_cast<int>(z.size());
    const auto solid = [&](int i, int j, int k) {
        return i >= 0 && j >= 0 && k >= 0 && i < nx - 1 && j < ny - 1 && k < nz - 1 &&
               (!filled || filled(i, j, k));
    };
    Mesh mesh;
    std::vector<int> number(x.size() * y.size() * z.size(), -1);
    const auto point = [&](int i, int j, int k) {
        int &n = number[static_cast<size_t>((k * ny + j) * nx + i)];
        if (n < 0)
        {
            n = static_cast<int>(mesh.points.size());
            mesh.points.push_back(
                {x[static_cast<size_t>(i)], y[static_cast<size_t>(j)], z[static_cast<size_t>(k)]});
        }
        return n;
    };
    // For each side of a cell: the cell beyond it, and its corners from the
    // bottom left on round, seen from outside (a top or bottom as if tipped
    // towards the viewer in front).
    struct Way
    {
        int step[3];
        int corners[4][3];
    };
    static const Way ways[6] = {
        {{-1, 0, 0}, {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}},
        {{1, 0, 0}, {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}}},
        {{0, -1, 0}, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}},
        {{0, 1, 0}, {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}}},
        {{0, 0, -1}, {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}}},
        {{0, 0, 1}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}},
    };
    for (int k = 0; k < nz - 1; ++k)
        for (int j = 0; j < ny - 1; ++j)
            for (int i = 0; i < nx - 1; ++i)
            {
                if (!solid(i, j, k))
                    continue;
                for (int side = 0; side < 6; ++side)
                {
                    const Way &way = ways[side];
                    if (solid(i + way.step[0], j + way.step[1], k + way.step[2]))
                        continue;
                    Face face;
                    face.tag = side;
                    for (size_t c = 0; c < 4; ++c)
                        face.corner[c] = point(i + way.corners[c][0], j + way.corners[c][1],
                                               k + way.corners[c][2]);
                    mesh.faces.push_back(face);
                }
            }
    return mesh;
}
