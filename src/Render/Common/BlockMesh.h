/************************************************************************
     File:        BlockMesh.h

     Comment:     The block worlds' chunk meshes (LandWorld, OceanWorld)
                  kept in vertex buffers on the graphics card.

                  They used to be display lists, which kept every vertex
                  as five float attributes (60 bytes) in the program's
                  own memory. A Mesh packs each vertex into 44 bytes
                  (normal and colour as bytes), with one range per
                  texture, and is drawn as the list was: GL_QUADS, the
                  textures bound by name (a texture pack's pictures go
                  into the same names), and afterwards the current
                  colour, normal and texture coordinates are the last
                  vertex's, as a display list leaves them.

                  All the meshes of one world live in one Arena: a few
                  large vertex buffers (pages) that are merged into one
                  once the world is built. A pass hands the Arena every
                  mesh it wants drawn, and the Arena draws them all with
                  one glMultiDrawArrays per texture, instead of binding a
                  buffer, setting the vertex arrays and drawing each
                  texture for every chunk on its own.

                  Texture unit 1's coordinate carries the extra lighting
                  data the shader reads (see AdvancedLighting). What a
                  texture is made of (Materials.h) goes with its range:
                  draw() sets texture unit 2's current coordinate to it
                  for that range's draw, and back to 0 afterwards.

                  Without that shader (Lighting off), the blocks used to be
                  lit by OpenGL's fixed lights. Step 5 of the move to
                  Vulkan (docs/adr/0022): they are lit by a small shader
                  instead, from Lights, the program's own copy of those
                  lights; VulkanTerrain lights them with the same sums
                  (src/Render/shaders/blocks.vert).
*************************************************************************/
#pragma once

#include <cstddef>
#include <vector>

namespace BlockMesh
{

struct Vertex
{
    float pos[3];
    float normal[3];
    float uv[2];
    float color[3];
    float extra[4]; // glow, sway, crystal light, sky light
    // leaves and plants: the light shader lets light through them (stored
    // as the colour's alpha, one step under full)
    float foliage = 0.0f;
};

typedef std::vector<std::vector<Vertex>> Batches; // one batch per texture

// How the blocks are lit without AdvancedLighting: OpenGL's fixed lighting
// with GL_COLOR_MATERIAL (the vertex colour is the material's ambient and
// diffuse colour), directional lights only, worked out at each vertex:
//
//   colour = vertex colour x (ambient + sum of diffuse[i] x max(0, n . direction[i]))
//
// each channel at most 1; the alpha is the vertex's. n is the vertex's
// normal in world space (the blocks are drawn without a model transform).
//
// Phase 3e of the Video Settings (docs/adr/0032): plus at most one lamp at
// a point (Spot, the train's headlight with Lighting: Classic), as OpenGL's
// fixed pipeline works out a spotlight, p being the vertex in world space:
//
//   l = (position - p) / |position - p|, d = |position - p|
//   reach = (l . -direction >= cos(cutoff) ? max(0, l . -direction)^exponent : 0)
//           / (attenuation[0] + attenuation[1] d + attenuation[2] d^2)
//   lamp = vertex colour x diffuse x reach x max(0, n . l)
//
// OpenGL's fixed pipeline adds the lamp to the colour before the clamp
// (the track and the train; Vulkan's models.vert alike). The blocks'
// shaders (kVertexShader, blocks.vert) add it after the clamp (`glow`):
// Classic's daylight already takes the faces facing up to 1, so before
// it the lamp would hardly show.
struct Spot
{
    bool on = false;
    float position[3] = {};           // world space
    float direction[3] = {0, 0, -1};  // where it points, unit length
    float diffuse[3] = {};            // its colour
    float cutoff = 180.0f;            // GL_SPOT_CUTOFF, degrees; 180: all round
    float exponent = 0.0f;            // GL_SPOT_EXPONENT
    float attenuation[3] = {1, 0, 0}; // constant, linear, quadratic
};

struct Lights
{
    bool on = true;             // false: the vertex colour as it is (GL_LIGHTING off)
    float ambient[3] = {};      // the light model's plus every light's ambient
    float direction[3][3] = {}; // towards each light, world space
    float diffuse[3][3] = {};   // 0 for a light that is off
    Spot spot;                  // the lamp (off: none)
};

// The lights TrainView::drawFrame() gives OpenGL when Lighting is off
// (glLightfv): white from above and the south, a dim yellow from the east,
// a dim blue from below; the Top view has only the first.
Lights basicLights(bool topView);

// The fixed lights OpenGL has now, as Lights: the directions taken back to
// world space through the current modelview matrix. False when they are
// something the shader does not do (more than three far lights, more than
// one lamp at a point or one with an ambient colour, no
// GL_COLOR_MATERIAL, a specular or emissive material, two-sided
// lighting); the blocks are then drawn by the fixed pipeline, as before.
bool fixedLights(Lights &lights);

// The lamp (Spot) as OpenGL's fixed light kSpotLight (GL_LIGHT0 + 3),
// given in world space: call it with the camera's modelview matrix
// current, as the other lights are given. Off: that light switched off.
constexpr int kSpotLight = 3;
void setSpotLight(const Spot &spot);
// cos(cutoff) as the shaders take it (-1 for 180: all round), worked out
// once on the processor, for OpenGL's shader and Vulkan's alike.
float cosCutoff(const Spot &spot);

// The OpenGL context is gone: the shader's name is dropped, and the next
// draw makes it again (LandWorld/OceanWorld::releaseResources); so are
// setCutoutPrograms()' names.
void forgetShader();
// For tests: false draws with the fixed lights again, to compare.
void useShader(bool on);

// While `cutout` (a shader that throws away the texels a cut-out texture
// leaves open) is bound, Arena::draw binds `opaque` (the same shader
// without that, its uniforms set alike) for the textures with no holes
// (PixelArt::uploadedSolid()), and `cutout` again after. A shader with a
// discard anywhere keeps the graphics card from testing and writing the
// depth before it runs, so every hidden block would be lit for nothing.
// AdvancedLighting::begin() and end() set it; 0, 0: off.
void setCutoutPrograms(unsigned int cutout, unsigned int opaque);

// As stored: 44 bytes.
struct PackedVertex
{
    float pos[3];
    float uv[2];
    float extra[4];
    signed char normal[4]; // -127..127, the fourth unused
    unsigned char color[4];
};

struct Range
{
    unsigned int texture;
    int first;
    int count;
    float material = 0.0f; // Materials::tag(), 0 for none
};

struct Mesh
{
    int page = -1;                    // the Arena page that holds it; -1: none
    std::vector<PackedVertex> memory; // pack()'s vertices, until an Arena takes them
    std::vector<Range> ranges;        // one per texture used; first counts from the
                                      // page's start (pack(): from memory's)
    Vertex last = {};                 // the current values a draw leaves
};

// Pack the batches into the order the display list drew them; textures[t]
// is the name batch t is drawn with, materials[t] (when there is one) what
// it is made of (Materials::tag()). No OpenGL.
Mesh pack(const Batches &batches, const std::vector<unsigned int> &textures,
          const std::vector<float> &materials = std::vector<float>());

// Bytes the vertices take.
size_t bytes(const Mesh &mesh);

// How far the water on land's vertex shader moves a vertex at most
// (landWaterMotion, LandWaterMotion.h: it bobs up to 0.24 down and sways
// 0.12 across), rounded up: the margin round the water's box below.
const float kWaterMotion = 0.5f;

// The box round the vertices, `margin` wider on every side (as far as a
// vertex shader may move them, kWaterMotion for the water on land). False, and lo and hi untouched, when
// there are none: the water's own box, so the frame can tell whether any
// of it is in view (LandWorld::waterInView, VulkanTerrain::hasLandWater).
bool bounds(const Batches &batches, float margin, float lo[3], float hi[3]);
bool bounds(const std::vector<PackedVertex> &vertices, float margin, float lo[3], float hi[3]);
// Might a camera at `eye` be in the water whose box this is? In the box, or
// under it: a pond has faces at its top alone, its bed the blocks', so its
// box does not reach down into it. (at worst the camera is in a cave under it)
inline bool maybeInWater(const float eye[3], const float lo[3], const float hi[3])
{
    return eye[0] >= lo[0] && eye[0] <= hi[0] && eye[1] <= hi[1] && eye[2] >= lo[2] &&
           eye[2] <= hi[2];
}

// A chunk of a block world as packed meshes in memory, for a renderer
// without OpenGL (VulkanTerrain): LandWorld::takePacked and, step 8c of the
// move to Vulkan, OceanWorld::takePacked hand them over, a range's texture
// being the world's own texture number.
struct PackedChunk
{
    Mesh solid, plant, water, glass;
    float lo[3], hi[3]; // the box around it, as the world's draw() culls it
};

// How many chunks Arena::draw() takes together, for this graphics card
// (the current context's GL_VENDOR; looked up once). Measured on a laptop
// with both (ADR 0018): an NVIDIA card is held back by the CPU, so the whole
// world in one window (0), fewest calls, is fastest (RTX 5060: 116 -> 194
// fps); a Radeon 860M is held back by its GPU, and grouping even four
// chunks' faces by texture costs it about 1 ms in the shadow maps and the
// land, so one chunk at a time (1), the order it drew before, which still
// saves its CPU time. Other cards are treated like the Radeon.
int drawWindow();
// The rule itself, for tests.
int windowFor(const char *vendor);

// Which faces Arena::draw() draws. A block world's faces are wound
// counter-clockwise seen from the side they face (their normal), so where a
// face's texture has no holes (PixelArt::uploadedSolid) its back can be
// culled: from behind it is always inside or under something that hides it.
// A texture with holes (leaves, flowers) keeps both sides, since through
// its holes the backs of the faces behind show. ADR 0029.
enum class Faces
{
    Both,
    CullSolidBacks,
};

// Whether a face wound counter-clockwise in object space is wound
// counter-clockwise on the screen under these matrices (column-major, as
// OpenGL keeps them): yes for an ordinary camera; no when one of them mirrors
// the picture, as the water's reflection (a mirrored modelview) and the Top
// view (a projection whose near plane is behind its far one) do.
bool counterClockwiseFront(const float modelview[16], const float projection[16]);

class Arena
{
  public:
    // Vertices in one page (32 MiB) unless a mesh needs more.
    static const int kPageVertices = (32 << 20) / static_cast<int>(sizeof(PackedVertex));

    explicit Arena(int pageVertices = kPageVertices);
    Arena(const Arena &) = delete;
    Arena &operator=(const Arena &) = delete;
    // Deletes no OpenGL names (there may be no context any more): call
    // release() first where there is one.
    ~Arena() = default;

    // Moves a packed mesh's vertices into the arena: into the last page if
    // they fit, else into a new one. With OpenGL 1.5 a page is a vertex
    // buffer (needs the context); without, it is kept in memory.
    Mesh add(Mesh packed);
    Mesh compile(const Batches &batches, const std::vector<unsigned int> &textures,
                 const std::vector<float> &materials = std::vector<float>())
    {
        return add(pack(batches, textures, materials));
    }

    // Once nothing more is coming: copies the pages into one vertex buffer
    // just large enough (OpenGL 3.1), so a pass binds one buffer and the
    // last page's spare room is given back. The meshes stay valid.
    void compact();

    // Draws the meshes (of this arena; empty ones are skipped) in one go.
    // They are taken window meshes at a time (0: all at once), in the order
    // given; within a window their ranges are put in order of buffer, then
    // texture name, then mesh. The vertex arrays are set only when the buffer
    // changes, and ranges that follow each other with the same texture (and
    // material) are bound once and drawn with one glMultiDrawArrays. See drawWindow() for
    // how many to take. Leaves the last texture bound and the current values
    // as the last non-empty mesh's last vertex. With no shader bound, the
    // blocks shader (Lights, fixedLights()) lights them in place of the
    // fixed pipeline, and is unbound after. With Faces::CullSolidBacks the
    // backs of the faces with a solid texture are culled (the front face
    // picked by counterClockwiseFront() from the current matrices); the
    // culling state is as it was after.
    void draw(const std::vector<const Mesh *> &meshes, int window = 0,
              Faces faces = Faces::Both) const;
    // The see-through faces (water, glass) drawn by draw() twice: first
    // only their depth, then their colour where it is the nearest
    // (GL_LEQUAL, the depth not written again), laid over the picture by
    // their alpha with the picture's alpha kept. So only the front face of
    // a body of water or a pane is blended over what is behind it, and the
    // faces inside it and at its back do not show through. The textures
    // and the state as they were (with GL_TEXTURE_2D on, GL_MODULATE).
    void drawSeeThrough(const std::vector<const Mesh *> &meshes, int window = 0) const;

    // Deletes the vertex buffers (in the current context) and empties it.
    // Meshes added before are no longer valid.
    void release();
    // The same when the context is already gone: the names are dropped
    // without deleting them, since in a new context they may be something
    // else's.
    void forget();

    size_t bytes() const;    // vertices held, in bytes
    size_t capacity() const; // bytes the pages take
    int buffers() const;     // vertex buffers (or memory pages) behind it

    // What draw() does, without OpenGL, for tests: one call per buffer and
    // texture.
    struct Call
    {
        int buffer; // which of buffers()
        unsigned int texture;
        float material;
        std::vector<int> first, count;
    };
    std::vector<Call> plan(const std::vector<const Mesh *> &meshes, int window = 0) const;

  private:
    struct Page
    {
        unsigned int buffer = 0;          // vertex buffer, 0 when in memory
        std::vector<PackedVertex> memory; // the vertices, only without buffers
        int base = 0;                     // where the page starts in its buffer
        int used = 0;
        int capacity = 0;
        int group = 0; // pages with the same group share a buffer
    };
    std::vector<Page> m_pages;
    int m_pageVertices;

    struct Item
    {
        int window; // which window of meshes
        int group;
        int page; // one of the group's pages (they share the buffer)
        unsigned int texture;
        float material;
        int first, count;
    };
    // filled by gather(): every range to draw, by group, then texture
    mutable std::vector<Item> m_items;
    mutable std::vector<int> m_first;
    mutable std::vector<int> m_count;
    const Mesh *gather(const std::vector<const Mesh *> &meshes, int window) const;
};

} // namespace BlockMesh
