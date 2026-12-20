#include "VoxelWorld.h"
#include "minefade_core.h"
#include "../mods/ModContentRegistry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <unistd.h>
#include <limits>
#include <set>
#include <system_error>
#include <stdexcept>
#include <utility>

namespace minefade {
namespace {
constexpr float kEpsilon = 0.0001f;
constexpr std::uint32_t kMaxSavedChunks = 4096u;
// Keep chunk-to-world coordinate arithmetic safely inside signed 32-bit range.
constexpr int kMaxSavedChunkCoordinate = 1000000;
constexpr float kMaxSavedPlayerXZ = static_cast<float>(kMaxSavedChunkCoordinate * VoxelWorld::kChunkSize);
constexpr float kMaxSavedPlayerY = 4096.0f;

Vec3 Subtract(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Normalize(const Vec3& v) {
    const float length = std::sqrt(std::max(v.x * v.x + v.y * v.y + v.z * v.z, kEpsilon));
    return {v.x / length, v.y / length, v.z / length};
}
bool IsLodDecorativeThin(const BlockDefinition& def) noexcept {
    const std::string_view key(def.key);
    // Never cull functional thin blocks such as rails, ladders, torches,
    // carpets, pressure plates, snow layers or vines.
    return key == "waterlily" || key == "end_rod";
}

int SelectChunkLod(int chunkX, int chunkZ, int centerChunkX, int centerChunkZ,
                   bool enabled) noexcept {
    if (!enabled) return 0;
    const int distance = std::max(std::abs(chunkX - centerChunkX),
                                  std::abs(chunkZ - centerChunkZ));
    return distance <= 1 ? 0 : (distance <= 2 ? 1 : 2);
}

std::uint32_t Hash(std::uint32_t x) {
    x ^= x >> 16u; x *= 0x7feb352du; x ^= x >> 15u; x *= 0x846ca68bu; x ^= x >> 16u;
    return x;
}
float Lerp(float a, float b, float t) { return a + (b - a) * t; }

bool IsValidBlock(BlockId block) {
    return GetBlockDefinition(block) != nullptr;
}

bool IsTargetable(BlockId block) {
    const BlockDefinition* def = GetBlockDefinition(block);
    return def != nullptr && def->shape != BlockShape::None;
}

bool ShouldHideFace(BlockId current, BlockId neighbor) {
    const BlockDefinition* currentDef = GetBlockDefinition(current);
    const BlockDefinition* neighborDef = GetBlockDefinition(neighbor);
    if (neighborDef == nullptr || currentDef == nullptr) return false;

    // Only a complete opaque cube can hide the whole adjacent cube face.
    // Partial voxels (slabs, stairs, fences, panes, doors, etc.) do not occupy
    // the full neighbouring cell and must not make its entire face disappear.
    const bool fullyOccludingCube = neighborDef->shape == BlockShape::Cube &&
        (neighborDef->flags & BlockOpaque) != 0u &&
        (neighborDef->flags & (BlockTransparent | BlockFluid)) == 0u;
    if (fullyOccludingCube) return true;

    // Suppress the internal shared face between identical transparent blocks.
    return current == neighbor && (currentDef->flags & BlockTransparent) != 0u;
}

std::array<float, 3> FaceShade(int face) {
    // Keep only a subtle baked face tint. OpenGL ES supplies the main
    // directional/hemisphere lighting; strong baked multipliers made side and
    // underside faces nearly black on lower-end mobile GPUs.
    switch (face) {
        case 2: return {1.00f, 1.00f, 1.00f}; // top
        case 3: return {0.88f, 0.88f, 0.88f}; // bottom
        case 0: case 1: return {0.94f, 0.94f, 0.94f};
        default: return {0.97f, 0.97f, 0.97f};
    }
}

void AddFace(std::vector<WorldVertex>& out, const std::array<Vec3, 4>& p,
             const std::array<float, 3>& color, std::uint16_t tile,
             float repeatU = 1.0f, float repeatV = 1.0f) {
    const Vec3 normal = Normalize(Cross(Subtract(p[1], p[0]), Subtract(p[2], p[0])));
    const std::array<std::array<float,2>,4> uv{{
        {{0.0f,0.0f}},{{repeatU,0.0f}},{{repeatU,repeatV}},{{0.0f,repeatV}}
    }};
    constexpr int order[6] = {0, 1, 2, 0, 2, 3};
    for (int i : order) {
        const std::size_t index = static_cast<std::size_t>(i);
        const Vec3& v = p[index];
        out.push_back({v.x,v.y,v.z,normal.x,normal.y,normal.z,
                       color[0],color[1],color[2],uv[index][0],uv[index][1],
                       static_cast<float>(tile)});
    }
}

std::uint16_t TileForFace(const BlockDefinition& def, int face) {
    if (face == 2) return def.tileTop;
    if (face == 3) return def.tileBottom;
    return def.tileSide;
}

void AppendBox(std::vector<WorldVertex>& out, float x0, float y0, float z0,
               float x1, float y1, float z1, const BlockDefinition& def,
               std::uint8_t faceMask = 0x3fu) {
    static constexpr std::array<std::array<Vec3,4>,6> kFaces{{
        {{{1,0,0},{1,1,0},{1,1,1},{1,0,1}}},
        {{{0,0,1},{0,1,1},{0,1,0},{0,0,0}}},
        {{{0,1,1},{1,1,1},{1,1,0},{0,1,0}}},
        {{{0,0,0},{1,0,0},{1,0,1},{0,0,1}}},
        {{{1,0,1},{1,1,1},{0,1,1},{0,0,1}}},
        {{{0,0,0},{0,1,0},{1,1,0},{1,0,0}}}
    }};
    for (int face=0;face<6;++face) {
        if ((faceMask & static_cast<std::uint8_t>(1u << static_cast<unsigned int>(face))) == 0u) continue;
        std::array<Vec3,4> points{};
        for (std::size_t i=0;i<4;++i) {
            const Vec3& p=kFaces[static_cast<std::size_t>(face)][i];
            points[i]={x0+(x1-x0)*p.x,y0+(y1-y0)*p.y,z0+(z1-z0)*p.z};
        }
        std::array<float, 3> shade = FaceShade(face);
        if ((def.flags & BlockFluid) != 0u) {
            // The renderer recognises these material tags and animates only the
            // exposed top vertices, while retaining separate water/lava palettes.
            const bool lava = std::string_view(def.key).find("lava") != std::string_view::npos;
            shade = lava ? std::array<float,3>{-2.0f, 0.0f, 0.0f}
                         : std::array<float,3>{-1.0f, 0.0f, 0.0f};
        }
        AddFace(out,points,shade,TileForFace(def,face));
    }
}

void AppendCrossPlant(std::vector<WorldVertex>& out, float x, float y, float z,
                      const BlockDefinition& def) {
    const auto appendDouble = [&out](Vec3 a, Vec3 b, Vec3 c, Vec3 d, std::uint16_t tile) {
        const Vec3 n=Normalize(Cross(Subtract(b,a),Subtract(c,a)));
        const std::array<Vec3,4> p{{a,b,c,d}};
        const std::array<std::array<float,2>,4> uv{{{{0,0}},{{1,0}},{{1,1}},{{0,1}}}};
        constexpr int order[6]={0,1,2,0,2,3};
        for (int i:order) { const auto j=static_cast<std::size_t>(i); const auto& q=p[j];
            out.push_back({q.x,q.y,q.z,n.x,n.y,n.z,1,1,1,uv[j][0],uv[j][1],static_cast<float>(tile)}); }
        constexpr int backOrder[6]={0,2,1,0,3,2};
        for (int i:backOrder) { const auto j=static_cast<std::size_t>(i); const auto& q=p[j];
            out.push_back({q.x,q.y,q.z,-n.x,-n.y,-n.z,1,1,1,uv[j][0],uv[j][1],static_cast<float>(tile)}); }
    };
    const std::string_view key = def.key != nullptr ? std::string_view(def.key) : std::string_view{};
    if (key.find("flower") != std::string_view::npos || key.find("petal") != std::string_view::npos) {
        std::uint32_t species = 2166136261u;
        for (const unsigned char ch : key) { species ^= static_cast<std::uint32_t>(ch); species *= 16777619u; }
        const bool tall = key.find("sunflower") != std::string_view::npos || key.find("lilac") != std::string_view::npos ||
                          key.find("rose_bush") != std::string_view::npos || key.find("peony") != std::string_view::npos ||
                          key.find("double_plant") != std::string_view::npos;
        const bool clustered = key.find("pink_petals") != std::string_view::npos || key.find("allium") != std::string_view::npos ||
                               key.find("lilac") != std::string_view::npos || key.find("peony") != std::string_view::npos;
        const float stemTop=tall?0.92f:0.68f, bloomY=tall?0.63f:0.39f;
        const float stemWidth=0.035f+static_cast<float>((species>>5u)%3u)*0.008f;
        appendDouble({x+0.5f-stemWidth,y,z+0.5f-stemWidth},{x+0.5f-stemWidth,y+stemTop,z+0.5f-stemWidth},
                     {x+0.5f+stemWidth,y+stemTop,z+0.5f+stemWidth},{x+0.5f+stemWidth,y,z+0.5f+stemWidth},def.tileBottom);
        appendDouble({x+0.5f-stemWidth,y,z+0.5f+stemWidth},{x+0.5f-stemWidth,y+stemTop,z+0.5f+stemWidth},
                     {x+0.5f+stemWidth,y+stemTop,z+0.5f-stemWidth},{x+0.5f+stemWidth,y,z+0.5f-stemWidth},def.tileBottom);
        const float bloomWidth=0.19f+static_cast<float>((species>>9u)%4u)*0.035f;
        const float bloomTop=std::min(0.99f,bloomY+0.20f+static_cast<float>((species>>13u)%3u)*0.045f);
        appendDouble({x+0.5f-bloomWidth,y+bloomY,z+0.5f-bloomWidth*0.28f},{x+0.5f-bloomWidth,y+bloomTop,z+0.5f-bloomWidth*0.28f},
                     {x+0.5f+bloomWidth,y+bloomTop,z+0.5f+bloomWidth*0.28f},{x+0.5f+bloomWidth,y+bloomY,z+0.5f+bloomWidth*0.28f},def.tileSide);
        appendDouble({x+0.5f-bloomWidth*0.28f,y+bloomY,z+0.5f+bloomWidth},{x+0.5f-bloomWidth*0.28f,y+bloomTop,z+0.5f+bloomWidth},
                     {x+0.5f+bloomWidth*0.28f,y+bloomTop,z+0.5f-bloomWidth},{x+0.5f+bloomWidth*0.28f,y+bloomY,z+0.5f-bloomWidth},def.tileSide);
        if (species%4u==1u || species%4u==3u) {
            const float extra=bloomWidth*0.68f;
            appendDouble({x+0.5f-extra,y+bloomY+0.035f,z+0.5f-extra},{x+0.5f-extra,y+bloomTop-0.015f,z+0.5f-extra},
                         {x+0.5f+extra,y+bloomTop-0.015f,z+0.5f+extra},{x+0.5f+extra,y+bloomY+0.035f,z+0.5f+extra},def.tileSide);
        }
        if (clustered) {
            const float offset=0.18f+static_cast<float>((species>>17u)%5u)*0.018f;
            for (const float sign : {-1.0f,1.0f}) { const float cx=x+0.5f+sign*offset;
                appendDouble({cx-0.11f,y+bloomY+0.08f,z+0.39f},{cx-0.11f,y+bloomTop,z+0.39f},
                             {cx+0.11f,y+bloomTop,z+0.61f},{cx+0.11f,y+bloomY+0.08f,z+0.61f},def.tileSide); }
        }
        if (tall) appendDouble({x+0.36f,y+0.27f,z+0.36f},{x+0.36f,y+0.44f,z+0.36f},
                               {x+0.64f,y+0.44f,z+0.64f},{x+0.64f,y+0.27f,z+0.64f},def.tileSide);
        return;
    }
    const float a=0.12f,b=0.88f;
    appendDouble({x+a,y,z+a},{x+a,y+0.9f,z+a},{x+b,y+0.9f,z+b},{x+b,y,z+b},def.tileSide);
    appendDouble({x+b,y,z+a},{x+b,y+0.9f,z+a},{x+a,y+0.9f,z+b},{x+a,y,z+b},def.tileSide);
}

template <typename GetBlock>
void AppendBlockShape(std::vector<WorldVertex>& out, int x, int y, int z,
                      BlockId block, const BlockDefinition& def, GetBlock&& getBlock) {
    const float fx = static_cast<float>(x);
    const float fy = static_cast<float>(y);
    const float fz = static_cast<float>(z);

    // Only suppress a box face when it lies on the cell boundary and the
    // neighbouring voxel really covers that boundary. Internal shape faces
    // (for example the stair riser) are retained deliberately.
    const auto boundaryMask = [&](float x0, float y0, float z0,
                                  float x1, float y1, float z1,
                                  std::uint8_t mask = 0x3fu) {
        if (std::abs(x1 - (fx + 1.0f)) < kEpsilon &&
            ShouldHideFace(block, getBlock(x + 1, y, z))) mask &= static_cast<std::uint8_t>(~(1u << 0u));
        if (std::abs(x0 - fx) < kEpsilon &&
            ShouldHideFace(block, getBlock(x - 1, y, z))) mask &= static_cast<std::uint8_t>(~(1u << 1u));
        if (std::abs(y1 - (fy + 1.0f)) < kEpsilon &&
            ShouldHideFace(block, getBlock(x, y + 1, z))) mask &= static_cast<std::uint8_t>(~(1u << 2u));
        if (std::abs(y0 - fy) < kEpsilon &&
            ShouldHideFace(block, getBlock(x, y - 1, z))) mask &= static_cast<std::uint8_t>(~(1u << 3u));
        if (std::abs(z1 - (fz + 1.0f)) < kEpsilon &&
            ShouldHideFace(block, getBlock(x, y, z + 1))) mask &= static_cast<std::uint8_t>(~(1u << 4u));
        if (std::abs(z0 - fz) < kEpsilon &&
            ShouldHideFace(block, getBlock(x, y, z - 1))) mask &= static_cast<std::uint8_t>(~(1u << 5u));
        return mask;
    };
    const auto boxWithMask = [&](float x0, float y0, float z0,
                                 float x1, float y1, float z1, std::uint8_t mask) {
        AppendBox(out, x0, y0, z0, x1, y1, z1, def,
                  boundaryMask(x0, y0, z0, x1, y1, z1, mask));
    };
    const auto box = [&](float x0, float y0, float z0,
                         float x1, float y1, float z1) {
        boxWithMask(x0, y0, z0, x1, y1, z1, 0x3fu);
    };

    switch (def.shape) {
        case BlockShape::None:
            return;
        case BlockShape::CrossPlant:
            AppendCrossPlant(out, fx, fy, fz, def);
            return;
        case BlockShape::Slab:
            box(fx, fy, fz, fx + 1.0f, fy + 0.5f, fz + 1.0f);
            return;
        case BlockShape::Stairs: {
            // Build the stair as two joined volumes, but never emit their
            // coincident internal top/bottom faces. The lower tread is exposed
            // only in front of the upper half.
            boxWithMask(fx, fy, fz, fx + 1.0f, fy + 0.5f, fz + 1.0f,
                static_cast<std::uint8_t>(0x3fu & ~(1u << 2u)));
            boxWithMask(fx, fy + 0.5f, fz + 0.5f, fx + 1.0f, fy + 1.0f, fz + 1.0f,
                static_cast<std::uint8_t>(0x3fu & ~(1u << 3u)));
            const float treadY = fy + 0.5f;
            const std::array<Vec3, 4> tread{{
                {fx, treadY, fz + 0.5f}, {fx + 1.0f, treadY, fz + 0.5f},
                {fx + 1.0f, treadY, fz}, {fx, treadY, fz}
            }};
            AddFace(out, tread, FaceShade(2), def.tileTop);
            return;
        }
        case BlockShape::Thin:
            if (std::string_view(def.key) == "bamboo" || std::string_view(def.key) == "end_rod") {
                box(fx + 0.39f, fy, fz + 0.39f, fx + 0.61f, fy + 1.0f, fz + 0.61f);
            } else if (std::string_view(def.key) == "waterlily") {
                box(fx + 0.04f, fy + 0.02f, fz + 0.04f, fx + 0.96f, fy + 0.10f, fz + 0.96f);
            } else if (std::string_view(def.key).find("torch") != std::string_view::npos) {
                box(fx + 0.42f, fy, fz + 0.42f, fx + 0.58f, fy + 0.72f, fz + 0.58f);
            } else if (std::string_view(def.key).find("rail") != std::string_view::npos ||
                       std::string_view(def.key).find("carpet") != std::string_view::npos ||
                       std::string_view(def.key).find("snow_layer") != std::string_view::npos ||
                       std::string_view(def.key).find("pressure_plate") != std::string_view::npos) {
                box(fx + 0.03f, fy, fz + 0.03f, fx + 0.97f, fy + 0.10f, fz + 0.97f);
            } else if (std::string_view(def.key).find("ladder") != std::string_view::npos ||
                       std::string_view(def.key).find("vine") != std::string_view::npos) {
                box(fx + 0.04f, fy + 0.04f, fz + 0.90f, fx + 0.96f, fy + 0.96f, fz + 1.0f);
            } else {
                box(fx + 0.15f, fy + 0.15f, fz + 0.15f,
                    fx + 0.85f, fy + 0.30f, fz + 0.85f);
            }
            return;
        case BlockShape::Pane:
            // Remove the four hidden faces where the two pane bars intersect.
            boxWithMask(fx + 0.43f, fy, fz, fx + 0.57f, fy + 1.0f, fz + 1.0f,
                static_cast<std::uint8_t>(0x3fu & ~(1u << 0u) & ~(1u << 1u)));
            boxWithMask(fx, fy, fz + 0.43f, fx + 1.0f, fy + 1.0f, fz + 0.57f,
                static_cast<std::uint8_t>(0x3fu & ~(1u << 4u) & ~(1u << 5u)));
            return;
        case BlockShape::Fence:
            box(fx + 0.38f, fy, fz + 0.38f, fx + 0.62f, fy + 1.0f, fz + 0.62f);
            box(fx + 0.10f, fy + 0.30f, fz + 0.43f, fx + 0.90f, fy + 0.42f, fz + 0.57f);
            box(fx + 0.10f, fy + 0.62f, fz + 0.43f, fx + 0.90f, fy + 0.74f, fz + 0.57f);
            box(fx + 0.43f, fy + 0.30f, fz + 0.10f, fx + 0.57f, fy + 0.42f, fz + 0.90f);
            box(fx + 0.43f, fy + 0.62f, fz + 0.10f, fx + 0.57f, fy + 0.74f, fz + 0.90f);
            return;
        case BlockShape::Door:
            box(fx + 0.03f, fy, fz + 0.88f, fx + 0.97f, fy + 1.0f, fz + 1.0f);
            return;
        case BlockShape::Trapdoor:
            box(fx, fy + 0.82f, fz, fx + 1.0f, fy + 1.0f, fz + 1.0f);
            return;
        case BlockShape::Fluid:
            // A fluid cell fills its voxel; adjacent identical fluids hide the
            // shared face instead of drawing transparent internal surfaces.
            box(fx, fy, fz, fx + 1.0f, fy + 1.0f, fz + 1.0f);
            return;
        case BlockShape::Scaffolding:
            box(fx + 0.06f, fy, fz + 0.06f, fx + 0.18f, fy + 1.0f, fz + 0.18f);
            box(fx + 0.82f, fy, fz + 0.06f, fx + 0.94f, fy + 1.0f, fz + 0.18f);
            box(fx + 0.06f, fy, fz + 0.82f, fx + 0.18f, fy + 1.0f, fz + 0.94f);
            box(fx + 0.82f, fy, fz + 0.82f, fx + 0.94f, fy + 1.0f, fz + 0.94f);
            box(fx + 0.12f, fy + 0.78f, fz + 0.12f,
                fx + 0.88f, fy + 0.90f, fz + 0.88f);
            return;
        case BlockShape::Cube:
        default:
            box(fx, fy, fz, fx + 1.0f, fy + 1.0f, fz + 1.0f);
            return;
    }
}
struct RayHit { int x{0},y{0},z{0}; int previousX{0},previousY{0},previousZ{0}; bool hit{false}; };
RayHit TraceVoxelRay(const VoxelWorld& world,const Vec3& origin,const Vec3& direction,float maxDistance) {
    RayHit result;
    const Vec3 dir=Normalize(direction);
    int x=static_cast<int>(std::floor(origin.x));
    int y=static_cast<int>(std::floor(origin.y));
    int z=static_cast<int>(std::floor(origin.z));
    result.previousX=x; result.previousY=y; result.previousZ=z;
    const int sx=(dir.x>0.0f)?1:((dir.x<0.0f)?-1:0);
    const int sy=(dir.y>0.0f)?1:((dir.y<0.0f)?-1:0);
    const int sz=(dir.z>0.0f)?1:((dir.z<0.0f)?-1:0);
    const float inf=std::numeric_limits<float>::infinity();
    const float dx=(sx==0)?inf:std::abs(1.0f/dir.x);
    const float dy=(sy==0)?inf:std::abs(1.0f/dir.y);
    const float dz=(sz==0)?inf:std::abs(1.0f/dir.z);
    float tx=(sx>0?(static_cast<float>(x+1)-origin.x):(origin.x-static_cast<float>(x)))*dx;
    float ty=(sy>0?(static_cast<float>(y+1)-origin.y):(origin.y-static_cast<float>(y)))*dy;
    float tz=(sz>0?(static_cast<float>(z+1)-origin.z):(origin.z-static_cast<float>(z)))*dz;
    if (sx == 0) tx = inf;
    if (sy == 0) ty = inf;
    if (sz == 0) tz = inf;
    float distance=0.0f;
    for(int step=0;step<4096 && distance<=maxDistance;++step) {
        const BlockId block=world.GetBlock(x,y,z);
        if(IsTargetable(block)) { result.x=x;result.y=y;result.z=z;result.hit=true;return result; }
        result.previousX=x;result.previousY=y;result.previousZ=z;
        if(tx<=ty && tx<=tz) { x+=sx;distance=tx;tx+=dx; }
        else if(ty<=tz) { y+=sy;distance=ty;ty+=dy; }
        else { z+=sz;distance=tz;tz+=dz; }
    }
    return result;
}

std::uint16_t RemapLegacyBlock(std::uint8_t oldId) {
    // MFVOX001 stored the first ten prototype IDs in a different order.
    static constexpr std::array<std::uint16_t,10> map{{0,2,3,1,12,17,24,9,16,15}};
    return oldId<map.size()?map[oldId]:0;
}
std::uint16_t RemapLegacyInventoryId(std::uint16_t oldId) {
    static constexpr std::array<std::uint16_t,10> map{{0,2,3,1,12,17,24,9,16,15}};
    return oldId<map.size()?map[oldId]:0;
}

} // namespace

VoxelWorld::VoxelWorld(std::uint32_t seed, bool flatWorld, bool generateStructures)
    : seed_(seed), flatWorld_(flatWorld), generateStructures_(generateStructures) {}

int VoxelWorld::FloorDiv(int value,int divisor) {
    int quotient=value/divisor; const int remainder=value%divisor;
    if(remainder!=0 && ((remainder<0)!=(divisor<0)))--quotient;
    return quotient;
}
int VoxelWorld::PositiveMod(int value,int divisor) {
    const int remainder=value%divisor; return remainder<0?remainder+divisor:remainder;
}
std::size_t VoxelWorld::Index(int x,int y,int z) {
    return static_cast<std::size_t>((y*kChunkSize+z)*kChunkSize+x);
}





VoxelWorld::Biome VoxelWorld::GetBiome(int x, int z) const {
    MfTerrainColumn sample{};
    if (minefade_terrain_sample_column(seed_, x, z, generationVersion_, flatWorld_ ? 1u : 0u, &sample) == 0u ||
        sample.biome > static_cast<std::uint8_t>(Biome::AlpineGrove)) {
        return Biome::Plains;
    }
    return static_cast<Biome>(sample.biome);
}

int VoxelWorld::TerrainHeight(int x, int z) const {
    MfTerrainColumn sample{};
    if (minefade_terrain_sample_column(seed_, x, z, generationVersion_,
            flatWorld_ ? 1u : 0u, &sample) == 0u) {
        return flatWorld_ ? 3 : kSeaLevel + 2;
    }
    return sample.height;
}

bool VoxelWorld::HasStoredChunk(int chunkX, int chunkZ) const {
    return storedChunkOffsets_.find({chunkX, chunkZ}) != storedChunkOffsets_.end();
}

bool VoxelWorld::LoadStoredChunk(int chunkX, int chunkZ, Chunk& output) const {
    const auto found = storedChunkOffsets_.find({chunkX, chunkZ});
    if (found == storedChunkOffsets_.end() || storagePath_.empty()) return false;
    try {
        std::ifstream file(storagePath_, std::ios::binary);
        if (!file) return false;
        file.seekg(static_cast<std::streamoff>(found->second), std::ios::beg);
        if (!file) return false;

        Chunk restored;
        restored.x = chunkX;
        restored.z = chunkZ;
        restored.revision = 1u;
        const auto bytes = static_cast<std::streamsize>(
            restored.blocks.size() * sizeof(BlockId));
        if (!file.read(reinterpret_cast<char*>(restored.blocks.data()), bytes)) return false;

        for (BlockId& block : restored.blocks) {
            const auto rawId = static_cast<std::uint16_t>(block);
            if (!IsValidBlock(block) &&
                rawId < static_cast<std::uint16_t>(BlockId::Count)) {
                block = BlockId::Air;
            }
        }
        output = std::move(restored);
        return true;
    } catch (...) {
        return false;
    }
}




VoxelWorld::Chunk VoxelWorld::MakeChunk(int chunkX,int chunkZ) const {
    const auto generationStarted = std::chrono::steady_clock::now();
    const auto recordGenerationTime = [this, generationStarted]() {
        const float elapsed = std::chrono::duration<float, std::milli>(
            std::chrono::steady_clock::now() - generationStarted).count();
        lastChunkBuildMs_->store(elapsed, std::memory_order_relaxed);
    };
    Chunk chunk; chunk.x=chunkX;chunk.z=chunkZ;
    if (flatWorld_) {
        // Classic Flat preset: one grass layer, two dirt layers and bedrock.
        // No caves, oceans, trees or structures are generated in this preset.
        for (int z = 0; z < kChunkSize; ++z) {
            for (int x = 0; x < kChunkSize; ++x) {
                chunk.blocks[Index(x, 0, z)] = BlockId::Bedrock;
                chunk.blocks[Index(x, 1, z)] = BlockId::Dirt;
                chunk.blocks[Index(x, 2, z)] = BlockId::Dirt;
                chunk.blocks[Index(x, 3, z)] = BlockId::Grass;
            }
        }
        recordGenerationTime();
        return chunk;
    }

    // The single Rust V1 pipeline prepares the columns, strata, caves, ores and water table.
    // C++ only resolves mod registrations and adds deterministic world content.
    std::array<MfTerrainColumn, MINEFADE_TERRAIN_COLUMN_COUNT> terrainColumns{};
    // Reuse per-worker scratch storage on the heap. Keeping these large arrays out
    // of static TLS avoids reserving roughly 450 KiB in every Android worker thread.
    thread_local std::unique_ptr<std::array<MfTerrainNoiseColumn, MINEFADE_TERRAIN_COLUMN_COUNT>> terrainNoiseScratch;
    if (!terrainNoiseScratch) {
        terrainNoiseScratch = std::make_unique<std::array<MfTerrainNoiseColumn, MINEFADE_TERRAIN_COLUMN_COUNT>>();
    }
    auto& terrainNoise = *terrainNoiseScratch;
    const bool rustTerrainReady = minefade_terrain_generate_chunk(
        seed_, chunkX, chunkZ, generationVersion_, 0u,
        terrainColumns.data(), static_cast<std::uint32_t>(terrainColumns.size()),
        terrainNoise.data(), static_cast<std::uint32_t>(terrainNoise.size())) != 0u;

    // Resolve mod-biome surface blocks on the C++ side, then pass only stable
    // numeric block IDs into Rust. No string pointers cross the FFI boundary.
    std::array<std::uint16_t, MINEFADE_TERRAIN_COLUMN_COUNT> customSurfaceBlocks{};
    std::array<std::uint16_t, MINEFADE_TERRAIN_COLUMN_COUNT> customFillerBlocks{};
    if (rustTerrainReady) {
        for (std::size_t i = 0; i < terrainColumns.size(); ++i) {
            const ModBiomeDefinition* customBiome = FindModBiomeForClimate(
                terrainColumns[i].temperature, terrainColumns[i].humidity);
            if (customBiome == nullptr) continue;
            const auto resolveOpaqueCube = [](const std::string& key) -> std::uint16_t {
                if (key.empty()) return 0u;
                const BlockId id = ResolveModBlockId(key);
                const BlockDefinition* definition = GetBlockDefinition(id);
                if (id == BlockId::Air || definition == nullptr ||
                    definition->shape != BlockShape::Cube ||
                    (definition->flags & BlockOpaque) == 0u) return 0u;
                return static_cast<std::uint16_t>(id);
            };
            customSurfaceBlocks[i] = resolveOpaqueCube(customBiome->surfaceBlock);
            customFillerBlocks[i] = resolveOpaqueCube(customBiome->fillerBlock);
        }
    }

    thread_local std::unique_ptr<std::array<std::uint16_t, kChunkVolume>> rustBlocksScratch;
    if (!rustBlocksScratch) {
        rustBlocksScratch = std::make_unique<std::array<std::uint16_t, kChunkVolume>>();
    }
    auto& rustBlocks = *rustBlocksScratch;
    const bool rustBuildReady = rustTerrainReady && minefade_terrain_build_chunk(
        seed_, chunkX, chunkZ, generationVersion_,
        terrainColumns.data(), static_cast<std::uint32_t>(terrainColumns.size()),
        terrainNoise.data(), static_cast<std::uint32_t>(terrainNoise.size()),
        customSurfaceBlocks.data(), customFillerBlocks.data(),
        static_cast<std::uint32_t>(customSurfaceBlocks.size()),
        rustBlocks.data(), static_cast<std::uint32_t>(rustBlocks.size())) != 0u;
    const bool rustVegetationReady = rustBuildReady && minefade_terrain_place_vegetation(
        seed_, chunkX, chunkZ, terrainColumns.data(),
        static_cast<std::uint32_t>(terrainColumns.size()), rustBlocks.data(),
        static_cast<std::uint32_t>(rustBlocks.size())) != 0u;
    if (!rustTerrainReady || !rustBuildReady) {
        const int safeSurface = std::clamp(kSeaLevel + 2, 5, kWorldHeight - 2);
        for (int z = 0; z < kChunkSize; ++z) {
            for (int x = 0; x < kChunkSize; ++x) {
                chunk.blocks[Index(x, 0, z)] = BlockId::Bedrock;
                for (int y = 1; y < safeSurface; ++y)
                    chunk.blocks[Index(x, y, z)] = y < 17 ? BlockId::Deepslate : BlockId::Stone;
                chunk.blocks[Index(x, safeSurface - 1, z)] = BlockId::Dirt;
                chunk.blocks[Index(x, safeSurface, z)] = BlockId::Grass;
            }
        }
        recordGenerationTime();
        return chunk;
    }


    // Flatten the mod registry into a stable, numeric snapshot. The Rust core
    // never receives C++ strings, vectors, or pointers into registry objects.
    thread_local std::vector<MfTerrainStructureDefinition> rustStructuresScratch;
    thread_local std::vector<MfTerrainStructureBlock> rustStructureBlocksScratch;
    auto& rustStructures = rustStructuresScratch;
    auto& rustStructureBlocks = rustStructureBlocksScratch;
    rustStructures.clear();
    rustStructureBlocks.clear();
    if (rustVegetationReady && generateStructures_) {
        for (const ModStructureDefinition& structure :
             ModContentRegistry::Instance().Structures()) {
            if (structure.blocks.empty() || structure.chance <= 0.0f ||
                rustStructures.size() >= 4096u) continue;
            const std::size_t firstBlock = rustStructureBlocks.size();
            bool representable = true;
            for (const ModStructureBlock& block : structure.blocks) {
                if (block.x < std::numeric_limits<std::int16_t>::min() ||
                    block.x > std::numeric_limits<std::int16_t>::max() ||
                    block.y < std::numeric_limits<std::int16_t>::min() ||
                    block.y > std::numeric_limits<std::int16_t>::max() ||
                    block.z < std::numeric_limits<std::int16_t>::min() ||
                    block.z > std::numeric_limits<std::int16_t>::max() ||
                    rustStructureBlocks.size() >= 65536u) {
                    representable = false;
                    break;
                }
                const BlockId blockId = ResolveModBlockId(block.blockId);
                rustStructureBlocks.push_back({
                    static_cast<std::int16_t>(block.x),
                    static_cast<std::int16_t>(block.y),
                    static_cast<std::int16_t>(block.z),
                    static_cast<std::uint16_t>(blockId),
                });
            }
            if (!representable) {
                rustStructureBlocks.resize(firstBlock);
                continue;
            }
            std::uint32_t structureHash = seed_ ^
                static_cast<std::uint32_t>(chunkX) * 0x9e3779b9u ^
                static_cast<std::uint32_t>(chunkZ) * 0x85ebca6bu;
            for (const unsigned char value : structure.id) {
                structureHash ^= static_cast<std::uint32_t>(value);
                structureHash *= 16777619u;
            }
            MfTerrainStructureDefinition snapshot{};
            snapshot.structure_hash = structureHash;
            snapshot.chance = structure.chance;
            snapshot.first_block = static_cast<std::uint32_t>(firstBlock);
            snapshot.block_count = static_cast<std::uint32_t>(
                rustStructureBlocks.size() - firstBlock);
            snapshot.replace_existing = structure.replaceExisting ? 1u : 0u;
            rustStructures.push_back(snapshot);
        }
    }
    const bool rustStructuresReady = rustVegetationReady &&
        minefade_terrain_place_structures(
            seed_, chunkX, chunkZ, terrainColumns.data(),
            static_cast<std::uint32_t>(terrainColumns.size()),
            rustStructures.data(), static_cast<std::uint32_t>(rustStructures.size()),
            rustStructureBlocks.data(), static_cast<std::uint32_t>(rustStructureBlocks.size()),
            rustBlocks.data(), static_cast<std::uint32_t>(rustBlocks.size()),
            static_cast<std::uint8_t>(generateStructures_ ? 1u : 0u)) != 0u;

    if (rustBuildReady) {
        for (std::size_t i = 0; i < rustBlocks.size(); ++i) {
            chunk.blocks[i] = static_cast<BlockId>(rustBlocks[i]);
        }
    }

    for(int z=0;z<kChunkSize;++z)for(int x=0;x<kChunkSize;++x) {
        const int wx=chunkX*kChunkSize+x,wz=chunkZ*kChunkSize+z;
        const std::size_t columnIndex = static_cast<std::size_t>(z * kChunkSize + x);
        const MfTerrainColumn& terrainColumn = terrainColumns[columnIndex];
        const Biome biome = static_cast<Biome>(terrainColumn.biome);
        const int height = terrainColumn.height;

        if (!rustVegetationReady) {
        const std::uint32_t cellHash=Hash(seed_^static_cast<std::uint32_t>((wx/7)*0x45d9f3bu)^static_cast<std::uint32_t>((wz/7)*0x119de1f3u));
        const bool treeCell=(cellHash%9u)==0u&&(x%7==3)&&(z%7==3);
        const bool forestBiome=biome==Biome::Forest||biome==Biome::Plains||biome==Biome::Swamp||
            biome==Biome::Taiga||biome==Biome::BirchForest||biome==Biome::DarkForest||
            biome==Biome::Jungle||biome==Biome::CherryGrove||biome==Biome::MangroveSwamp||
            biome==Biome::RedwoodForest||biome==Biome::AutumnForest||biome==Biome::AlpineGrove;
        const int trunkHeight=(biome==Biome::Jungle?7:(biome==Biome::RedwoodForest?10:(biome==Biome::AlpineGrove?5:4)))+static_cast<int>((cellHash>>9u)%3u);
        if(treeCell&&forestBiome&&height+trunkHeight+2<kWorldHeight) {
            const bool cherry=biome==Biome::CherryGrove;
            const bool mangrove=biome==Biome::MangroveSwamp;
            const bool autumn=biome==Biome::AutumnForest;
            const bool alpine=biome==Biome::AlpineGrove;
            const BlockId trunk=cherry?BlockId::CherryLog:(mangrove?BlockId::MangroveLog:
                (biome==Biome::RedwoodForest?BlockId::RedwoodLog:
                 (autumn?BlockId::AutumnLog:(alpine?BlockId::AlpineLog:BlockId::Log))));
            const BlockId leaves=cherry?BlockId::CherryLeaves:(mangrove?BlockId::MangroveLeaves:
                (biome==Biome::RedwoodForest?BlockId::RedwoodLeaves:
                 (autumn?BlockId::AutumnLeaves:(alpine?BlockId::AlpineLeaves:
                 ((biome==Biome::Taiga||biome==Biome::DarkForest)?BlockId::Leaves2:BlockId::Leaves)))));
            for(int dy=1;dy<=trunkHeight;++dy)chunk.blocks[Index(x,height+dy,z)]=trunk;
            const int crownRadius=biome==Biome::Jungle?3:(biome==Biome::RedwoodForest?1:2);
            for(int dy=trunkHeight-2;dy<=trunkHeight+2;++dy) {
                const int layerRadius=biome==Biome::RedwoodForest?1+std::max(0,trunkHeight+2-dy)/4:(alpine&&dy>=trunkHeight?1:crownRadius);
                for(int dz=-layerRadius;dz<=layerRadius;++dz)for(int dx=-layerRadius;dx<=layerRadius;++dx) {
                    const int radius=std::abs(dx)+std::abs(dz)+(dy==trunkHeight+2?1:0);
                    if(radius>layerRadius*2)continue;
                    const int lx=x+dx,lz=z+dz;
                    if(lx>=0&&lx<kChunkSize&&lz>=0&&lz<kChunkSize&&
                       chunk.blocks[Index(lx,height+dy,lz)]==BlockId::Air)
                        chunk.blocks[Index(lx,height+dy,lz)]=leaves;
                }
            }
            if(mangrove&&height>kSeaLevel-1) {
                for(int dx=-1;dx<=1;++dx)for(int dz=-1;dz<=1;++dz)
                    if((dx==0)!=(dz==0)) {
                        const int lx=x+dx,lz=z+dz;
                        if(lx>=0&&lx<kChunkSize&&lz>=0&&lz<kChunkSize)
                            chunk.blocks[Index(lx,height-1,lz)]=BlockId::MuddyMangroveRoots;
                    }
            }
        }
        // Small ground cover and mineral rubble diversify plains, taiga-like
        // clearings and rocky highlands without forcing expensive structure jobs.
        if((cellHash%31u)==0u&&(biome==Biome::Forest||biome==Biome::Plains||biome==Biome::BirchForest||biome==Biome::CherryGrove)&&
           height+1<kWorldHeight&&chunk.blocks[Index(x,height+1,z)]==BlockId::Air) {
            chunk.blocks[Index(x,height+1,z)]=(cellHash&0x100u)?BlockId::YellowFlower:BlockId::RedFlower;
        }
        if(biome==Biome::MushroomFields && height+1<kWorldHeight && (cellHash%23u)==0u &&
           chunk.blocks[Index(x,height+1,z)]==BlockId::Air)
            chunk.blocks[Index(x,height+1,z)]=(cellHash&0x200u)?BlockId::RedMushroom:BlockId::BrownMushroom;
        if(biome==Biome::IceSpikes && height+7<kWorldHeight && (cellHash%41u)==0u) {
            const int spike=3+static_cast<int>((cellHash>>10u)%5u);
            for(int dy=1;dy<=spike;++dy)
                chunk.blocks[Index(x,height+dy,z)]=(dy%3==0)?BlockId::BlueIce:BlockId::PackedIce;
        }
        if(biome==Biome::Badlands && height+4<kWorldHeight && (cellHash%39u)==0u) {
            for(int dy=1;dy<=3;++dy)chunk.blocks[Index(x,height+dy,z)]=BlockId::HardenedClay;
        }
        if((cellHash%127u)==0u&&biome==Biome::Mountains&&height+2<kWorldHeight) {
            chunk.blocks[Index(x,height+1,z)]=BlockId::Cobblestone;
            if(x+1<kChunkSize)chunk.blocks[Index(x+1,height+1,z)]=BlockId::Stone;
            if(z+1<kChunkSize)chunk.blocks[Index(x,height+1,z+1)]=BlockId::Cobblestone;
        }
        if((biome==Biome::Desert || biome==Biome::Savanna) && height+4<kWorldHeight && (cellHash%47u)==0u) {
            const int cactusHeight=2+static_cast<int>((cellHash>>8u)%3u);
            // Keep columns separated and away from chunk seams so asynchronous
            // neighbour generation cannot produce touching cactus columns.
            bool adjacentCactus = x == 0 || x == kChunkSize - 1 ||
                                  z == 0 || z == kChunkSize - 1;
            for (int checkY = 1; !adjacentCactus && checkY < kWorldHeight; ++checkY) {
                if ((x > 0 && chunk.blocks[Index(x - 1, checkY, z)] == BlockId::Cactus) ||
                    (z > 0 && chunk.blocks[Index(x, checkY, z - 1)] == BlockId::Cactus))
                    adjacentCactus = true;
            }
            if (!adjacentCactus)
                for(int dy=1;dy<=cactusHeight;++dy)
                    chunk.blocks[Index(x,height+dy,z)]=BlockId::Cactus;
        }
        }
    }

    if (!rustStructuresReady) {
    // Deterministic surface ruins (phase 3). Each ruin is wholly contained in
    // its owning chunk, so loading chunks in a different order cannot leave
    // half-structures at borders. No existing block IDs or save formats change.
    const int ruinCenterX = chunkX * kChunkSize + kChunkSize / 2;
    const int ruinCenterZ = chunkZ * kChunkSize + kChunkSize / 2;
    const std::size_t ruinCenterColumn = static_cast<std::size_t>(
        (kChunkSize / 2) * kChunkSize + kChunkSize / 2);
    const Biome ruinBiome = rustTerrainReady
        ? static_cast<Biome>(terrainColumns[ruinCenterColumn].biome)
        : GetBiome(ruinCenterX, ruinCenterZ);
    const bool dryLand = ruinBiome != Biome::Ocean && ruinBiome != Biome::River &&
        ruinBiome != Biome::Beach && ruinBiome != Biome::Swamp &&
        ruinBiome != Biome::MangroveSwamp;
    const std::uint32_t ruinHash = Hash(seed_ ^
        (static_cast<std::uint32_t>(chunkX) * 0x9e3779b9u) ^
        (static_cast<std::uint32_t>(chunkZ) * 0x85ebca6bu) ^ 0x5255494eu);
    const int ruinBaseY = rustTerrainReady
        ? terrainColumns[ruinCenterColumn].height : TerrainHeight(ruinCenterX, ruinCenterZ);
    if (generateStructures_ && dryLand && ruinBaseY > kSeaLevel + 2 && ruinHash % 9u == 0u &&
        ruinBaseY + 4 < kWorldHeight) {
        constexpr int kMin = 5;
        constexpr int kMax = 11;
        for (int z = kMin; z <= kMax; ++z) {
            for (int x = kMin; x <= kMax; ++x) {
                const bool northSouthWall = (z == kMin || z == kMax);
                const bool eastWestWall = (x == kMin || x == kMax);
                if (!northSouthWall && !eastWestWall) continue;
                const bool entrance = (northSouthWall && x == 8) ||
                                      (eastWestWall && z == 8);
                if (entrance) continue;

                const int worldX = chunkX * kChunkSize + x;
                const int worldZ = chunkZ * kChunkSize + z;
                const std::size_t surfaceColumn = static_cast<std::size_t>(z * kChunkSize + x);
                const int surfaceY = rustTerrainReady
                    ? terrainColumns[surfaceColumn].height : TerrainHeight(worldX, worldZ);
                if (surfaceY <= kSeaLevel || surfaceY + 3 >= kWorldHeight) continue;
                const std::uint32_t wallHash = Hash(ruinHash ^
                    static_cast<std::uint32_t>(x * 31 + z * 17));
                const BlockId wall = (wallHash % 5u == 0u) ? BlockId::MossyCobblestone
                    : ((wallHash % 7u == 0u) ? BlockId::Stonebrick
                                              : BlockId::Stonebrick);
                chunk.blocks[Index(x, surfaceY + 1, z)] = wall;

                const bool corner = (x == kMin || x == kMax) &&
                                    (z == kMin || z == kMax);
                if (corner && (wallHash & 1u) == 0u)
                    chunk.blocks[Index(x, surfaceY + 2, z)] = BlockId::MossyCobblestone;
            }
        }

        // A small broken altar distinguishes the ruin from natural rubble.
        const int altarWorldX = ruinCenterX;
        const int altarWorldZ = ruinCenterZ;
        const int altarY = TerrainHeight(altarWorldX, altarWorldZ);
        if (altarY > kSeaLevel && altarY + 2 < kWorldHeight) {
            chunk.blocks[Index(8, altarY + 1, 8)] = BlockId::Stonebrick;
            chunk.blocks[Index(7, altarY + 1, 8)] = BlockId::MossyCobblestone;
            chunk.blocks[Index(9, altarY + 1, 8)] = BlockId::MossyCobblestone;
            if ((ruinHash & 2u) != 0u)
                chunk.blocks[Index(8, altarY + 1, 7)] = BlockId::Stonebrick;
        }
    }

    // Custom structures are generated deterministically from the world seed,
    // chunk coordinates and namespaced structure id. A structure is placed only
    // when every block remains inside its owning chunk, preventing streaming
    // order from leaving half-built structures across chunk borders.
    if (generateStructures_) {
        const int anchorWorldX = chunkX * kChunkSize + kChunkSize / 2;
        const int anchorWorldZ = chunkZ * kChunkSize + kChunkSize / 2;
        const int anchorY = TerrainHeight(anchorWorldX, anchorWorldZ);
        for (const ModStructureDefinition& structure :
             ModContentRegistry::Instance().Structures()) {
            if (structure.blocks.empty() || structure.chance <= 0.0f) continue;
            std::uint32_t structureHash = seed_ ^
                static_cast<std::uint32_t>(chunkX) * 0x9e3779b9u ^
                static_cast<std::uint32_t>(chunkZ) * 0x85ebca6bu;
            for (const unsigned char value : structure.id) {
                structureHash ^= static_cast<std::uint32_t>(value);
                structureHash *= 16777619u;
            }
            const float roll = static_cast<float>(Hash(structureHash)) /
                static_cast<float>(std::numeric_limits<std::uint32_t>::max());
            if (roll >= structure.chance) continue;
            bool fitsChunk = true;
            for (const ModStructureBlock& block : structure.blocks) {
                if (block.x < -7 || block.x > 7 || block.z < -7 || block.z > 7 ||
                    anchorY + block.y < 0 || anchorY + block.y >= kWorldHeight ||
                    ResolveModBlockId(block.blockId) == BlockId::Air) {
                    fitsChunk = false;
                    break;
                }
            }
            if (!fitsChunk) continue;
            for (const ModStructureBlock& block : structure.blocks) {
                const int x = kChunkSize / 2 + block.x;
                const int z = kChunkSize / 2 + block.z;
                const int y = anchorY + block.y;
                const BlockId existing = chunk.blocks[Index(x, y, z)];
                if (existing != BlockId::Air && !structure.replaceExisting) continue;
                chunk.blocks[Index(x, y, z)] = ResolveModBlockId(block.blockId);
            }
        }
    }

    }

    // Unified terrain V1 adds deterministic biome landmarks to every new non-flat world.
    if (generateStructures_ && !flatWorld_) {
        const int centerX = kChunkSize / 2;
        const int centerZ = kChunkSize / 2;
        const std::size_t centerIndex = static_cast<std::size_t>(centerZ * kChunkSize + centerX);
        const int baseY = terrainColumns[centerIndex].height;
        const Biome centerBiome = rustTerrainReady
            ? static_cast<Biome>(terrainColumns[centerIndex].biome)
            : GetBiome(chunkX * kChunkSize + centerX, chunkZ * kChunkSize + centerZ);
        const auto landmarkHash = [&](std::uint32_t salt) {
            return Hash(seed_ ^ static_cast<std::uint32_t>(chunkX) * 0x9e3779b9u ^
                        static_cast<std::uint32_t>(chunkZ) * 0x85ebca6bu ^ salt);
        };
        const auto validSite = [&](int minX, int maxX, int minZ, int maxZ) {
            if (baseY <= kSeaLevel + 1 || baseY + 8 >= kWorldHeight) return false;
            for (const int x : {minX, maxX}) for (const int z : {minZ, maxZ}) {
                const int sampleHeight = terrainColumns[static_cast<std::size_t>(z * kChunkSize + x)].height;
                if (std::abs(sampleHeight - baseY) > 2) return false;
            }
            for (int z = minZ; z <= maxZ; ++z) for (int x = minX; x <= maxX; ++x) {
                const BlockId ground = chunk.blocks[Index(x, baseY, z)];
                if (ground == BlockId::Water || ground == BlockId::FlowingWater ||
                    ground == BlockId::Lava || ground == BlockId::FlowingLava) return false;
                for (int y = baseY + 1; y <= baseY + 6; ++y) {
                    const BlockId existing = chunk.blocks[Index(x, y, z)];
                    if (existing != BlockId::Air && existing != BlockId::Tallgrass &&
                        existing != BlockId::YellowFlower && existing != BlockId::RedFlower &&
                        existing != BlockId::SnowLayer) return false;
                }
            }
            return true;
        };
        const auto put = [&chunk](int x, int y, int z, BlockId id) {
            if (x >= 0 && x < kChunkSize && z >= 0 && z < kChunkSize &&
                y >= 0 && y < kWorldHeight) chunk.blocks[Index(x, y, z)] = id;
        };
        const bool land = centerBiome != Biome::Ocean && centerBiome != Biome::River &&
            centerBiome != Biome::Beach && centerBiome != Biome::Swamp &&
            centerBiome != Biome::MangroveSwamp && centerBiome != Biome::WarmOcean &&
            centerBiome != Biome::LukewarmOcean && centerBiome != Biome::ColdOcean &&
            centerBiome != Biome::DeepOcean && centerBiome != Biome::DeepColdOcean &&
            centerBiome != Biome::DeepFrozenOcean;

        // Forest watchtower with an elevated platform, fences and ladder access.
        if (land && (centerBiome == Biome::Forest || centerBiome == Biome::Plains ||
            centerBiome == Biome::Taiga || centerBiome == Biome::BirchForest ||
            centerBiome == Biome::DarkForest || centerBiome == Biome::OldGrowthPineTaiga ||
            centerBiome == Biome::CherryGrove) && landmarkHash(0x544f5745u) % 61u == 0u &&
            validSite(5, 11, 5, 11)) {
            for (int dy = 1; dy <= 6; ++dy) {
                put(6, baseY + dy, 6, BlockId::Log);
                put(10, baseY + dy, 6, BlockId::Log);
                put(6, baseY + dy, 10, BlockId::Log);
                put(10, baseY + dy, 10, BlockId::Log);
            }
            for (int z = 6; z <= 10; ++z) for (int x = 6; x <= 10; ++x)
                put(x, baseY + 4, z, BlockId::Planks);
            for (int x = 6; x <= 10; ++x) {
                put(x, baseY + 5, 6, BlockId::Fence);
                put(x, baseY + 5, 10, BlockId::Fence);
            }
            for (int z = 7; z <= 9; ++z) {
                put(6, baseY + 5, z, BlockId::Fence);
                put(10, baseY + 5, z, BlockId::Fence);
            }
            for (int x = 7; x <= 9; ++x) for (int z = 7; z <= 9; ++z)
                put(x, baseY + 6, z, BlockId::Planks);
            for (int dy = 1; dy <= 4; ++dy) put(8, baseY + dy, 6, BlockId::Ladder);
            put(8, baseY + 5, 8, BlockId::Torch);
        }

        // Desert well: sandstone perimeter, recessed water and four roof posts.
        if (land && (centerBiome == Biome::Desert || centerBiome == Biome::DesertLakes ||
            centerBiome == Biome::Savanna || centerBiome == Biome::SavannaPlateau) &&
            landmarkHash(0x57454c4cu) % 47u == 0u && validSite(6, 10, 6, 10)) {
            for (int z = 6; z <= 10; ++z) for (int x = 6; x <= 10; ++x) {
                if (x == 6 || x == 10 || z == 6 || z == 10)
                    put(x, baseY + 1, z, BlockId::Sandstone);
            }
            for (int z = 7; z <= 9; ++z) for (int x = 7; x <= 9; ++x)
                put(x, baseY + 1, z, BlockId::Water);
            for (const int x : {6, 10}) for (const int z : {6, 10}) {
                for (int dy = 2; dy <= 4; ++dy) put(x, baseY + dy, z, BlockId::Sandstone);
                put(x, baseY + 5, z, BlockId::StoneSlab);
            }
            for (int x = 7; x <= 9; ++x) {
                put(x, baseY + 5, 6, BlockId::StoneSlab);
                put(x, baseY + 5, 10, BlockId::StoneSlab);
            }
            for (int z = 7; z <= 9; ++z) {
                put(6, baseY + 5, z, BlockId::StoneSlab);
                put(10, baseY + 5, z, BlockId::StoneSlab);
            }
        }

        // Snow shrine: low stone ring, alternating mossy blocks and ice monolith.
        if (land && (centerBiome == Biome::Snow || centerBiome == Biome::SnowyPlains ||
            centerBiome == Biome::SnowyTaiga || centerBiome == Biome::IceSpikes) &&
            landmarkHash(0x534e4f57u) % 73u == 0u && validSite(5, 11, 5, 11)) {
            for (int z = 5; z <= 11; ++z) for (int x = 5; x <= 11; ++x) {
                const int edge = std::min(std::min(x - 5, 11 - x), std::min(z - 5, 11 - z));
                if (edge == 0) put(x, baseY + 1, z, BlockId::Stonebrick);
                else if (edge == 1 && (x + z) % 2 == 0)
                    put(x, baseY + 1, z, BlockId::MossyCobblestone);
            }
            put(8, baseY + 1, 8, BlockId::BlueIce);
            put(8, baseY + 2, 8, BlockId::PackedIce);
            put(8, baseY + 3, 8, BlockId::BlueIce);
            for (const int x : {6, 10}) for (const int z : {6, 10}) {
                put(x, baseY + 2, z, BlockId::Stonebrick);
                put(x, baseY + 3, z, BlockId::Torch);
            }
        }
    }

    recordGenerationTime();
    return chunk;
}

const VoxelWorld::Chunk* VoxelWorld::FindChunk(int chunkX,int chunkZ) const {
    const auto it=chunks_.find({chunkX,chunkZ});return it==chunks_.end()?nullptr:&it->second;
}
VoxelWorld::Chunk* VoxelWorld::FindChunk(int chunkX,int chunkZ) {
    const auto it=chunks_.find({chunkX,chunkZ});return it==chunks_.end()?nullptr:&it->second;
}

void VoxelWorld::InvalidateChunkMesh(int chunkX, int chunkZ) {
    worldRevision_ = worldRevision_ == std::numeric_limits<std::uint64_t>::max()
        ? 1u : worldRevision_ + 1u;
    dirtyChunkMeshes_.insert({chunkX, chunkZ});
    // Neighbour edits affect this mesh too. Advance every resident chunk's
    // revision so asynchronous results based on older neighbour voxels are
    // rejected, not just results for the chunk containing the edited block.
    if (Chunk* chunk = FindChunk(chunkX, chunkZ)) {
        chunk->revision = chunk->revision == std::numeric_limits<std::uint64_t>::max()
            ? 1u : chunk->revision + 1u;
    }
}

void VoxelWorld::InvalidateChunkAndNeighbors(int chunkX, int chunkZ) {
    InvalidateChunkMesh(chunkX, chunkZ);
    InvalidateChunkMesh(chunkX - 1, chunkZ);
    InvalidateChunkMesh(chunkX + 1, chunkZ);
    InvalidateChunkMesh(chunkX, chunkZ - 1);
    InvalidateChunkMesh(chunkX, chunkZ + 1);
}
void VoxelWorld::StartNextChunkJob() {
    // Thread creation is optional: on devices that temporarily cannot allocate
    // another worker, keep the world playable and let PumpChunkGeneration build
    // one missing chunk synchronously per frame instead.
    if (asyncGenerationDisabled_) return;
    while (pendingChunkJobs_.size() < kChunkWorkerCount && !generationQueue_.empty()) {
        const auto key = generationQueue_.front();
        generationQueue_.pop_front();
        const int chunkX = key.first;
        const int chunkZ = key.second;
        ChunkJob job;
        job.key = key;
        job.requestEpoch = generationRequestEpoch_;
        try {
            job.future = std::async(std::launch::async, [this, chunkX, chunkZ]() {
                if (!HasStoredChunk(chunkX, chunkZ)) return MakeChunk(chunkX, chunkZ);
                Chunk restored;
                if (!LoadStoredChunk(chunkX, chunkZ, restored))
                    throw std::runtime_error("Could not restore persisted Minefade chunk");
                return restored;
            });
            pendingChunkJobs_.push_back(std::move(job));
        } catch (const std::system_error&) {
            asyncGenerationDisabled_ = true;
            generationQueue_.push_front(key);
            break;
        }
    }
}

void VoxelWorld::RequestGenerateAround(int worldX, int worldZ, int radiusInChunks,
                                         float forwardX, float forwardZ) {
    const int centerX = FloorDiv(worldX, kChunkSize);
    const int centerZ = FloorDiv(worldZ, kChunkSize);
    radiusInChunks = std::clamp(radiusInChunks, 0, 16);
    const float forwardLength = std::sqrt(forwardX * forwardX + forwardZ * forwardZ);
    if (std::isfinite(forwardLength) && forwardLength > 0.0001f) {
        forwardX /= forwardLength;
        forwardZ /= forwardLength;
    } else {
        forwardX = 0.0f;
        forwardZ = 0.0f;
    }
    // Eight-way heading quantisation prevents a new streaming epoch on every
    // tiny camera movement while still reprioritising when the player turns.
    const int directionX = forwardX > 0.382683f ? 1 : (forwardX < -0.382683f ? -1 : 0);
    const int directionZ = forwardZ > 0.382683f ? 1 : (forwardZ < -0.382683f ? -1 : 0);

    // The engine requests terrain every frame. A repeated request for the same
    // chunk window and heading is not a new generation epoch.
    const bool sameWindow = generationWindowValid_ &&
        generationWindowCenterX_ == centerX && generationWindowCenterZ_ == centerZ &&
        generationWindowRadius_ == radiusInChunks;
    const bool sameHeading = generationWindowDirectionX_ == directionX &&
                             generationWindowDirectionZ_ == directionZ;
    if (sameWindow && sameHeading) {
        StartNextChunkJob();
        return;
    }
    generationWindowValid_ = true;
    generationWindowCenterX_ = centerX;
    generationWindowCenterZ_ = centerZ;
    generationWindowRadius_ = radiusInChunks;
    generationWindowDirectionX_ = directionX;
    generationWindowDirectionZ_ = directionZ;

    // A heading-only reprioritisation keeps in-flight jobs valid. A genuinely
    // new player window advances the epoch so results from distant regions drop.
    if (!sameWindow) {
        if (generationRequestEpoch_ == std::numeric_limits<std::uint64_t>::max())
            generationRequestEpoch_ = 1u;
        else
            ++generationRequestEpoch_;
    }
    generationQueue_.clear();
    queuedChunks_.clear();

    std::vector<std::pair<int, int>> missing;
    for (int z = centerZ - radiusInChunks; z <= centerZ + radiusInChunks; ++z) {
        for (int x = centerX - radiusInChunks; x <= centerX + radiusInChunks; ++x) {
            const auto key = std::make_pair(x, z);
            if (chunks_.find(key) != chunks_.end()) continue;
            const bool alreadyBuilding = std::any_of(
                pendingChunkJobs_.begin(), pendingChunkJobs_.end(),
                [&key, this](const ChunkJob& job) {
                    return job.requestEpoch == generationRequestEpoch_ && job.key == key;
                });
            if (alreadyBuilding) continue;
            missing.push_back(key);
        }
    }
    std::sort(missing.begin(), missing.end(), [centerX, centerZ, forwardX, forwardZ](const auto& a, const auto& b) {
        const int da = (a.first - centerX) * (a.first - centerX) + (a.second - centerZ) * (a.second - centerZ);
        const int db = (b.first - centerX) * (b.first - centerX) + (b.second - centerZ) * (b.second - centerZ);
        if (da != db) return da < db;
        // Within the same distance ring, build chunks ahead of the camera first.
        const float aheadA = static_cast<float>(a.first - centerX) * forwardX +
                             static_cast<float>(a.second - centerZ) * forwardZ;
        const float aheadB = static_cast<float>(b.first - centerX) * forwardX +
                             static_cast<float>(b.second - centerZ) * forwardZ;
        if (aheadA != aheadB) return aheadA > aheadB;
        return a.second == b.second ? a.first < b.first : a.second < b.second;
    });
    for (const auto& key : missing) {
        generationQueue_.push_back(key);
        queuedChunks_.insert(key);
    }
    StartNextChunkJob();
}

bool VoxelWorld::PumpChunkGeneration() {
    bool addedChunk = false;
    for (std::size_t i = 0; i < pendingChunkJobs_.size();) {
        ChunkJob& job = pendingChunkJobs_[i];
        if (job.future.valid() &&
            job.future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            const auto key = job.key;
            const std::uint64_t requestEpoch = job.requestEpoch;
            try {
                Chunk chunk = job.future.get();
                if (requestEpoch == generationRequestEpoch_) {
                    queuedChunks_.erase(key);
                    const auto completedKey = std::make_pair(chunk.x, chunk.z);
                    if (chunks_.find(completedKey) == chunks_.end()) {
                        chunks_.emplace(completedKey, std::move(chunk));
                        InvalidateChunkAndNeighbors(completedKey.first, completedKey.second);
                        addedChunk = true;
                    }
                }
                // Old-window results are consumed and dropped, never published.
            } catch (...) {
                if (requestEpoch == generationRequestEpoch_) {
                    asyncGenerationDisabled_ = true;
                    queuedChunks_.erase(key);
                    if (chunks_.find(key) == chunks_.end() &&
                        !HasStoredChunk(key.first, key.second)) {
                        Chunk chunk = MakeChunk(key.first, key.second);
                        chunks_.emplace(key, std::move(chunk));
                        InvalidateChunkAndNeighbors(key.first, key.second);
                        addedChunk = true;
                    }
                }
            }
            pendingChunkJobs_.erase(pendingChunkJobs_.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    StartNextChunkJob();
    if (asyncGenerationDisabled_ && !generationQueue_.empty()) {
        const auto key = generationQueue_.front();
        generationQueue_.pop_front();
        queuedChunks_.erase(key);
        if (chunks_.find(key) == chunks_.end()) {
            Chunk chunk;
            if (HasStoredChunk(key.first, key.second)) {
                if (!LoadStoredChunk(key.first, key.second, chunk)) {
                    // Retry next pump. Never replace a saved chunk with new terrain
                    // just because its persisted payload cannot be read right now.
                    generationQueue_.push_front(key);
                    queuedChunks_.insert(key);
                    return addedChunk;
                }
            } else {
                chunk = MakeChunk(key.first, key.second);
            }
            chunks_.emplace(key, std::move(chunk));
            InvalidateChunkAndNeighbors(key.first, key.second);
            addedChunk = true;
        }
    }
    return addedChunk;
}

void VoxelWorld::CancelBackgroundWork() {
    // Invalidate every outstanding request before waiting. Workers only build
    // local Chunk values; none of their results are published after this point.
    generationRequestEpoch_ = generationRequestEpoch_ ==
            std::numeric_limits<std::uint64_t>::max()
        ? 1u : generationRequestEpoch_ + 1u;
    generationWindowValid_ = false;
    generationQueue_.clear();
    queuedChunks_.clear();

    for (ChunkJob& job : pendingChunkJobs_) {
        if (!job.future.valid()) continue;
        try {
            (void)job.future.get();
        } catch (...) {
            // A cancelled worker result is intentionally discarded.
        }
    }
    pendingChunkJobs_.clear();
    DiscardPendingMeshBuild();
}

void VoxelWorld::WaitForChunkGeneration() {
    while (!pendingChunkJobs_.empty() || !generationQueue_.empty()) {
        StartNextChunkJob();
        if (asyncGenerationDisabled_ && !generationQueue_.empty()) {
            const auto key = generationQueue_.front();
            generationQueue_.pop_front();
            queuedChunks_.erase(key);
            if (chunks_.find(key) == chunks_.end()) {
                Chunk chunk;
                if (HasStoredChunk(key.first, key.second)) {
                    if (!LoadStoredChunk(key.first, key.second, chunk)) continue;
                } else {
                    chunk = MakeChunk(key.first, key.second);
                }
                chunks_.emplace(key, std::move(chunk));
                InvalidateChunkAndNeighbors(key.first, key.second);
            }
            continue;
        }
        if (pendingChunkJobs_.empty()) continue;
        ChunkJob job = std::move(pendingChunkJobs_.front());
        pendingChunkJobs_.erase(pendingChunkJobs_.begin());
        if (job.future.valid()) {
            const std::uint64_t requestEpoch = job.requestEpoch;
            try {
                Chunk chunk = job.future.get();
                if (requestEpoch == generationRequestEpoch_) {
                    queuedChunks_.erase(job.key);
                    const auto key = std::make_pair(chunk.x, chunk.z);
                    if (chunks_.find(key) == chunks_.end()) {
                        chunks_.emplace(key, std::move(chunk));
                        InvalidateChunkAndNeighbors(key.first, key.second);
                    }
                }
            } catch (...) {
                if (requestEpoch == generationRequestEpoch_) {
                    asyncGenerationDisabled_ = true;
                    queuedChunks_.erase(job.key);
                    if (chunks_.find(job.key) == chunks_.end() &&
                        !HasStoredChunk(job.key.first, job.key.second)) {
                        Chunk chunk = MakeChunk(job.key.first, job.key.second);
                        chunks_.emplace(job.key, std::move(chunk));
                        InvalidateChunkAndNeighbors(job.key.first, job.key.second);
                    }
                }
            }
        }
    }
}

std::size_t VoxelWorld::PendingChunkCount() const {
    return generationQueue_.size() + pendingChunkJobs_.size();
}

void VoxelWorld::DiscardPendingMeshBuild() {
    if (!pendingMeshBuild_.valid()) return;
    // World replacement must not publish a result built from the previous
    // world, even when the new world happens to reuse the same chunk revision.
    pendingMeshBuild_.wait();
    try {
        (void)pendingMeshBuild_.get();
    } catch (...) {
        // A failed background build is safely discarded with the old world.
    }
}

void VoxelWorld::GenerateAround(int worldX,int worldZ,int radiusInChunks) {
    generationWindowValid_ = false;
    DiscardPendingMeshBuild();
    WaitForChunkGeneration();
    generationQueue_.clear();
    queuedChunks_.clear();
    const int centerX=FloorDiv(worldX,kChunkSize),centerZ=FloorDiv(worldZ,kChunkSize);
    radiusInChunks=std::clamp(radiusInChunks,0,16);
    for(int z=centerZ-radiusInChunks;z<=centerZ+radiusInChunks;++z)
        for(int x=centerX-radiusInChunks;x<=centerX+radiusInChunks;++x)
            if (chunks_.find({x,z}) == chunks_.end()) {
                Chunk chunk;
                if (HasStoredChunk(x, z)) {
                    if (!LoadStoredChunk(x, z, chunk)) continue;
                } else {
                    chunk = MakeChunk(x, z);
                }
                chunks_.emplace(std::make_pair(x,z), std::move(chunk));
                InvalidateChunkAndNeighbors(x,z);
            }
}

BlockId VoxelWorld::GetBlock(int x,int y,int z) const {
    if(y<0||y>=kWorldHeight)return BlockId::Air;
    const int cx=FloorDiv(x,kChunkSize),cz=FloorDiv(z,kChunkSize);
    const Chunk* chunk=FindChunk(cx,cz);if(chunk==nullptr)return BlockId::Air;
    const BlockId block=chunk->blocks[Index(PositiveMod(x,kChunkSize),y,PositiveMod(z,kChunkSize))];
    return IsValidBlock(block)?block:BlockId::Air;
}

bool VoxelWorld::SetBlock(int x,int y,int z,BlockId block) {
    if (y < 0 || y >= kWorldHeight || !IsValidBlock(block)) return false;
    Chunk* chunk = FindChunk(FloorDiv(x, kChunkSize), FloorDiv(z, kChunkSize));
    if (chunk == nullptr) return false;
    const int localX = PositiveMod(x, kChunkSize);
    const int localZ = PositiveMod(z, kChunkSize);
    BlockId& stored = chunk->blocks[Index(localX, y, localZ)];
    if (stored == block) return true;

    // Cacti need a supporting block and a clear horizontal perimeter.
    if (block == BlockId::Cactus) {
        const BlockId support = GetBlock(x, y - 1, z);
        if (support != BlockId::Sand && support != BlockId::Grass &&
            support != BlockId::Cactus) return false;
        if (GetBlock(x + 1, y, z) != BlockId::Air ||
            GetBlock(x - 1, y, z) != BlockId::Air ||
            GetBlock(x, y, z + 1) != BlockId::Air ||
            GetBlock(x, y, z - 1) != BlockId::Air) return false;
    }

    const BlockId previous = stored;
    stored = block;
    InvalidateChunkMesh(chunk->x, chunk->z);
    if (localX == 0) InvalidateChunkMesh(chunk->x - 1, chunk->z);
    if (localX == kChunkSize - 1) InvalidateChunkMesh(chunk->x + 1, chunk->z);
    if (localZ == 0) InvalidateChunkMesh(chunk->x, chunk->z - 1);
    if (localZ == kChunkSize - 1) InvalidateChunkMesh(chunk->x, chunk->z + 1);

    // Breaking any cactus segment removes every segment above it.
    if (previous == BlockId::Cactus && block != BlockId::Cactus &&
        y + 1 < kWorldHeight && GetBlock(x, y + 1, z) == BlockId::Cactus)
        (void)SetBlock(x, y + 1, z, BlockId::Air);

    // Placing any non-air block horizontally beside a cactus breaks the plant.
    if (block != BlockId::Air && block != BlockId::Cactus) {
        constexpr int offsets[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (const auto& offset : offsets) {
            const int nx = x + offset[0], nz = z + offset[1];
            if (GetBlock(nx, y, nz) == BlockId::Cactus)
                (void)SetBlock(nx, y, nz, BlockId::Air);
        }
    }
    return true;
}
std::size_t VoxelWorld::StepFluids(int centerWorldX, int centerWorldY, int centerWorldZ,
                                    int radiusInBlocks, std::size_t maxChanges) {
    if (maxChanges == 0u) return 0u;
    radiusInBlocks = std::clamp(radiusInBlocks, 1, 12);
    maxChanges = std::min<std::size_t>(maxChanges, 256u);

    struct FluidEdit { int x; int y; int z; BlockId block; };
    std::vector<FluidEdit> edits;
    edits.reserve(maxChanges);

    // Limit vertical work to the player's nearby fluid volume. Read every
    // candidate from one snapshot, then commit after the scan so iteration
    // order cannot make a fluid travel multiple cells in one tick.
    const int minY = std::clamp(centerWorldY - 8, 1, kWorldHeight - 2);
    const int maxY = std::clamp(centerWorldY + 8, minY, kWorldHeight - 2);
    for (int y = minY; y <= maxY && edits.size() < maxChanges; ++y) {
        for (int z = centerWorldZ - radiusInBlocks;
             z <= centerWorldZ + radiusInBlocks && edits.size() < maxChanges; ++z) {
            for (int x = centerWorldX - radiusInBlocks;
                 x <= centerWorldX + radiusInBlocks && edits.size() < maxChanges; ++x) {
                const BlockId center = GetBlock(x, y, z);
                if (center != BlockId::Air && center != BlockId::FlowingLava &&
                    center != BlockId::Lava) continue;

                const auto id = [](BlockId block) {
                    return static_cast<std::uint16_t>(block);
                };
                std::uint16_t next = id(center);
                const std::uint8_t valid = minefade_fluid_next_cell(
                    id(center), id(GetBlock(x, y + 1, z)),
                    IsSolid(x, y - 1, z) ? 1u : 0u,
                    id(GetBlock(x, y, z - 1)), id(GetBlock(x + 1, y, z)),
                    id(GetBlock(x, y, z + 1)), id(GetBlock(x - 1, y, z)),
                    &next);
                if (valid != 0u && next != id(center) && IsValidBlock(static_cast<BlockId>(next))) {
                    edits.push_back({x, y, z, static_cast<BlockId>(next)});
                }
            }
        }
    }

    std::size_t committed = 0u;
    for (const FluidEdit& edit : edits) {
        if (SetBlock(edit.x, edit.y, edit.z, edit.block)) ++committed;
    }
    return committed;
}

bool VoxelWorld::IsSolid(int x,int y,int z) const {
    const BlockId block=GetBlock(x,y,z);return HasBlockFlag(block,BlockCollidable);
}
bool VoxelWorld::IsOpaque(int x,int y,int z) const {
    const BlockId block=GetBlock(x,y,z);return HasBlockFlag(block,BlockOpaque);
}
int VoxelWorld::GetSurfaceHeight(int x, int z) const {
    // Resolve the owning chunk once rather than performing up to 96 ordered-map
    // lookups through IsSolid/GetBlock for a single terrain column.
    const Chunk* chunk = FindChunk(FloorDiv(x, kChunkSize), FloorDiv(z, kChunkSize));
    if (chunk == nullptr) return 0;
    const int localX = PositiveMod(x, kChunkSize);
    const int localZ = PositiveMod(z, kChunkSize);
    for (int y = kWorldHeight - 1; y >= 0; --y) {
        const BlockId block = chunk->blocks[Index(localX, y, localZ)];
        if (HasBlockFlag(block, BlockCollidable)) return y;
    }
    return 0;
}

std::uint64_t VoxelWorld::MinimapRegionRevision(int centerX, int centerZ, int radius) const noexcept {
    const int safeRadius = std::clamp(radius, 0, 256);
    const int minChunkX = FloorDiv(centerX - safeRadius, kChunkSize);
    const int maxChunkX = FloorDiv(centerX + safeRadius, kChunkSize);
    const int minChunkZ = FloorDiv(centerZ - safeRadius, kChunkSize);
    const int maxChunkZ = FloorDiv(centerZ + safeRadius, kChunkSize);
    std::uint64_t hash = 1469598103934665603ull;
    for (int cz = minChunkZ; cz <= maxChunkZ; ++cz) {
        for (int cx = minChunkX; cx <= maxChunkX; ++cx) {
            const Chunk* chunk = FindChunk(cx, cz);
            const std::uint64_t key =
                (static_cast<std::uint64_t>(static_cast<std::uint32_t>(cx)) << 32u) |
                static_cast<std::uint32_t>(cz);
            hash ^= key;
            hash *= 1099511628211ull;
            hash ^= chunk != nullptr ? chunk->revision : 0u;
            hash *= 1099511628211ull;
        }
    }
    return hash;
}

bool VoxelWorld::GetMinimapSurfaceSample(int x, int z,
        MinimapSurfaceSample& output) const noexcept {
    output = {};
    const Chunk* chunk = FindChunk(FloorDiv(x, kChunkSize), FloorDiv(z, kChunkSize));
    if (chunk == nullptr) return false;

    // Cache each 16x16 chunk's surface summary once. A 64x64 minimap then
    // reuses these 256 column samples until that chunk's revision changes.
    if (chunk->minimapSurfaceCacheRevision != chunk->revision) {
        for (int localZ = 0; localZ < kChunkSize; ++localZ) {
            for (int localX = 0; localX < kChunkSize; ++localX) {
                MinimapSurfaceSample sample{};
                for (int y = kWorldHeight - 1; y >= 0; --y) {
                    const BlockId block = chunk->blocks[Index(localX, y, localZ)];
                    if (!HasBlockFlag(block, BlockCollidable)) continue;
                    sample.height = y;
                    sample.surfaceBlock = block;
                    const BlockId above = y + 1 < kWorldHeight
                        ? chunk->blocks[Index(localX, y + 1, localZ)] : BlockId::Air;
                    sample.water = HasBlockFlag(block, BlockFluid) || HasBlockFlag(above, BlockFluid);
                    for (int waterY = y + 1; !sample.water && waterY <= kSeaLevel; ++waterY) {
                        if (waterY >= kWorldHeight) break;
                        sample.water = HasBlockFlag(
                            chunk->blocks[Index(localX, waterY, localZ)], BlockFluid);
                    }
                    break;
                }
                chunk->minimapSurfaceCache[
                    static_cast<std::size_t>(localZ * kChunkSize + localX)] = sample;
            }
        }
        chunk->minimapSurfaceCacheRevision = chunk->revision;
    }

    const int localX = PositiveMod(x, kChunkSize);
    const int localZ = PositiveMod(z, kChunkSize);
    output = chunk->minimapSurfaceCache[
        static_cast<std::size_t>(localZ * kChunkSize + localX)];
    return true;
}

bool VoxelWorld::GetRayTargetBlock(const Vec3& origin, const Vec3& direction, float maxDistance,
                                   Vec3* targetBlock, BlockId* targetType) const {
    if (maxDistance <= 0.0f) return false;
    const RayHit hit = TraceVoxelRay(*this, origin, direction, maxDistance);
    if (!hit.hit) return false;
    const BlockId block = GetBlock(hit.x, hit.y, hit.z);
    if (!IsTargetable(block)) return false;
    if (targetBlock != nullptr)
        *targetBlock = {static_cast<float>(hit.x), static_cast<float>(hit.y), static_cast<float>(hit.z)};
    if (targetType != nullptr) *targetType = block;
    return true;
}

bool VoxelWorld::BreakRay(const Vec3& origin,const Vec3& direction,float maxDistance,Vec3* brokenBlock,BlockId* brokenType) {
    if(maxDistance<=0.0f)return false;
    const RayHit hit=TraceVoxelRay(*this,origin,direction,maxDistance);if(!hit.hit)return false;
    const BlockId block=GetBlock(hit.x,hit.y,hit.z);
    const BlockDefinition* definition=GetBlockDefinition(block);
    // Unbreakable blocks (for example bedrock) remain protected by the world rules.
    if(definition==nullptr || definition->hardness<0.0f)return false;
    if(!SetBlock(hit.x,hit.y,hit.z,BlockId::Air))return false;
    if(brokenBlock)*brokenBlock={static_cast<float>(hit.x),static_cast<float>(hit.y),static_cast<float>(hit.z)};
    if(brokenType)*brokenType=block;
    return true;
}
bool VoxelWorld::GetPlacementTargetBlock(const Vec3& origin,const Vec3& direction,float maxDistance,
                                         Vec3* placementBlock) const {
    if (maxDistance <= 0.0f) return false;
    const RayHit hit = TraceVoxelRay(*this, origin, direction, maxDistance);
    if (!hit.hit || hit.previousY < 0 || hit.previousY >= kWorldHeight ||
        IsSolid(hit.previousX, hit.previousY, hit.previousZ)) return false;
    if (placementBlock != nullptr)
        *placementBlock = {static_cast<float>(hit.previousX), static_cast<float>(hit.previousY),
                           static_cast<float>(hit.previousZ)};
    return true;
}

bool VoxelWorld::PlaceRay(const Vec3& origin,const Vec3& direction,float maxDistance,BlockId block,
                          Vec3* placedBlock) {
    const BlockDefinition* definition=GetBlockDefinition(block);
    if(maxDistance<=0.0f||definition==nullptr||(definition->flags&BlockPlaceable)==0u)return false;
    Vec3 target{};
    if (!GetPlacementTargetBlock(origin, direction, maxDistance, &target)) return false;
    const int x = static_cast<int>(target.x), y = static_cast<int>(target.y), z = static_cast<int>(target.z);
    if(!SetBlock(x,y,z,block))return false;
    if(placedBlock!=nullptr)*placedBlock=target;
    return true;
}

void VoxelWorld::BuildMesh(std::vector<WorldVertex>& output,int centerWorldX,int centerWorldZ,
                           int radiusInChunks,std::vector<WorldVertex>* transparentOutput,
                           std::vector<ChunkMeshRange>* chunkRanges,
                           std::size_t meshBuildBudget,
                           bool collectMergedMesh, bool lodEnabled) const {
    output.clear();
    if (transparentOutput != nullptr) transparentOutput->clear();
    if (chunkRanges != nullptr) chunkRanges->clear();

    // The low-quality gameplay path builds one dirty chunk asynchronously. It
    // snapshots only the source chunk and its four neighbours, then compiles
    // one immutable mesh away from the GL thread. Balanced/high profiles use
    // the bounded multiworker batch path below.
    const bool useBackgroundSingleChunk = meshBuildBudget == 1u && !collectMergedMesh &&
        transparentOutput == nullptr && chunkRanges == nullptr &&
        !asyncMeshBuildDisabled_;
    if (useBackgroundSingleChunk) {
        const int centerChunkX = FloorDiv(centerWorldX, kChunkSize);
        const int centerChunkZ = FloorDiv(centerWorldZ, kChunkSize);
        const auto pruneOutsideRadius = [this, centerChunkX, centerChunkZ, radiusInChunks]() {
            if (radiusInChunks < 0) return;
            for (auto it = chunkMeshCache_.begin(); it != chunkMeshCache_.end();) {
                if (std::abs(it->first.first - centerChunkX) > radiusInChunks ||
                    std::abs(it->first.second - centerChunkZ) > radiusInChunks) {
                    it = chunkMeshCache_.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = dirtyChunkMeshes_.begin(); it != dirtyChunkMeshes_.end();) {
                if (std::abs(it->first - centerChunkX) > radiusInChunks ||
                    std::abs(it->second - centerChunkZ) > radiusInChunks) {
                    it = dirtyChunkMeshes_.erase(it);
                } else {
                    ++it;
                }
            }
        };

        if (pendingMeshBuild_.valid()) {
            if (pendingMeshBuild_.wait_for(std::chrono::seconds(0)) !=
                std::future_status::ready) {
                pruneOutsideRadius();
                return;
            }
            try {
                AsyncMeshBuildResult completed = pendingMeshBuild_.get();
                const std::array<std::pair<int, int>, 5> completedNeighbourhood{{
                    completed.key,
                    {completed.key.first - 1, completed.key.second},
                    {completed.key.first + 1, completed.key.second},
                    {completed.key.first, completed.key.second - 1},
                    {completed.key.first, completed.key.second + 1}
                }};
                const Chunk* current = FindChunk(completed.key.first, completed.key.second);
                std::array<std::uint64_t, 5> liveRevisions{};
                for (std::size_t neighbour = 0;
                     neighbour < completedNeighbourhood.size(); ++neighbour) {
                    const auto& key = completedNeighbourhood[neighbour];
                    const Chunk* live = FindChunk(key.first, key.second);
                    liveRevisions[neighbour] = live != nullptr ? live->revision : 0u;
                }
                // Rust owns the final publication guard so the same revision
                // contract is unit-tested alongside the Rust mesher.
                const bool snapshotStillCurrent = current != nullptr &&
                    minefade_render_mesh_revisions_match(
                        completed.neighbourhoodRevisions.data(), liveRevisions.data()) != 0u;
                if (snapshotStillCurrent) {
                    chunkMeshCache_[completed.key] = std::move(completed.mesh);
                    dirtyChunkMeshes_.erase(completed.key);
                } else if (current != nullptr) {
                    // Any source or halo neighbour edit invalidates face visibility
                    // at chunk seams; never publish the stale snapshot.
                    dirtyChunkMeshes_.insert(completed.key);
                }
            } catch (...) {
                // Retain the safe synchronous builder as a last-resort fallback
                // for devices that cannot create background worker threads.
                asyncMeshBuildDisabled_ = true;
            }
        }

        if (!asyncMeshBuildDisabled_ && !pendingMeshBuild_.valid()) {
            std::vector<const Chunk*> candidates;
            candidates.reserve(chunks_.size());
            for (const auto& entry : chunks_) {
                const int cx = entry.first.first;
                const int cz = entry.first.second;
                if (radiusInChunks >= 0 &&
                    (std::abs(cx - centerChunkX) > radiusInChunks ||
                     std::abs(cz - centerChunkZ) > radiusInChunks)) continue;
                candidates.push_back(&entry.second);
            }
            std::sort(candidates.begin(), candidates.end(),
                [centerChunkX, centerChunkZ](const Chunk* a, const Chunk* b) {
                    const int da = std::max(std::abs(a->x - centerChunkX),
                                            std::abs(a->z - centerChunkZ));
                    const int db = std::max(std::abs(b->x - centerChunkX),
                                            std::abs(b->z - centerChunkZ));
                    if (da != db) return da < db;
                    if (a->x != b->x) return a->x < b->x;
                    return a->z < b->z;
                });

            const Chunk* target = nullptr;
            int targetLod = 0;
            for (const Chunk* chunk : candidates) {
                const int expectedLod = SelectChunkLod(chunk->x, chunk->z,
                    centerChunkX, centerChunkZ, lodEnabled);
                const auto key = std::make_pair(chunk->x, chunk->z);
                const auto cached = chunkMeshCache_.find(key);
                const bool needsBuild = cached == chunkMeshCache_.end() ||
                    dirtyChunkMeshes_.find(key) != dirtyChunkMeshes_.end() ||
                    cached->second.lod != expectedLod;
                if (needsBuild) {
                    target = chunk;
                    targetLod = expectedLod;
                    break;
                }
            }

            if (target != nullptr) {
                const auto targetKey = std::make_pair(target->x, target->z);
                const std::uint64_t sourceRevision = target->revision;
                std::map<std::pair<int, int>, Chunk> snapshotChunks;
                std::map<std::pair<int, int>, ChunkMeshCache> snapshotCaches;
                std::set<std::pair<int, int>> snapshotDirty;
                const std::array<std::pair<int, int>, 5> neighbourhood{{
                    targetKey,
                    {target->x - 1, target->z},
                    {target->x + 1, target->z},
                    {target->x, target->z - 1},
                    {target->x, target->z + 1}
                }};

                for (const auto& key : neighbourhood) {
                    const int distance = std::max(std::abs(key.first - centerChunkX),
                                                  std::abs(key.second - centerChunkZ));
                    if (radiusInChunks >= 0 && distance > radiusInChunks) continue;
                    const Chunk* source = FindChunk(key.first, key.second);
                    if (source == nullptr) continue;
                    snapshotChunks.emplace(key, *source);

                    ChunkMeshCache placeholder;
                    const auto previous = chunkMeshCache_.find(key);
                    // Mark neighbour placeholders with the LOD expected for
                    // this camera ring; only the explicitly dirty target should
                    // be rebuilt by the one-chunk async worker.
                    placeholder.lod = SelectChunkLod(key.first, key.second,
                        centerChunkX, centerChunkZ, lodEnabled);
                    placeholder.revision = previous == chunkMeshCache_.end()
                        ? 0u : previous->second.revision;
                    snapshotCaches.emplace(key, std::move(placeholder));
                    if (key == targetKey) snapshotDirty.insert(key);
                }

                if (snapshotChunks.find(targetKey) != snapshotChunks.end()) {
                    std::array<std::uint64_t, 5> neighbourhoodRevisions{};
                    for (std::size_t neighbour = 0; neighbour < neighbourhood.size(); ++neighbour) {
                        const Chunk* source = FindChunk(neighbourhood[neighbour].first,
                                                        neighbourhood[neighbour].second);
                        neighbourhoodRevisions[neighbour] = source != nullptr ? source->revision : 0u;
                    }
                    const std::uint32_t snapshotSeed = seed_;
                    try {
                        pendingMeshBuild_ = std::async(std::launch::async,
                            [snapshotSeed, targetKey, sourceRevision, neighbourhoodRevisions,
                             centerWorldX, centerWorldZ, radiusInChunks, targetLod, lodEnabled,
                             snapshotChunks = std::move(snapshotChunks),
                             snapshotCaches = std::move(snapshotCaches),
                             snapshotDirty = std::move(snapshotDirty)]() mutable {
                                VoxelWorld snapshot(snapshotSeed);
                                snapshot.chunks_ = std::move(snapshotChunks);
                                snapshot.chunkMeshCache_ = std::move(snapshotCaches);
                                snapshot.dirtyChunkMeshes_ = std::move(snapshotDirty);
                                // The worker must execute the original one-chunk
                                // mesher, not schedule a nested task of its own.
                                snapshot.asyncMeshBuildDisabled_ = true;
                                std::vector<WorldVertex> unusedMergedMesh;
                                snapshot.BuildMesh(unusedMergedMesh, centerWorldX, centerWorldZ,
                                                   radiusInChunks, nullptr, nullptr, 1u, false, lodEnabled);
                                const auto built = snapshot.chunkMeshCache_.find(targetKey);
                                if (built == snapshot.chunkMeshCache_.end() ||
                                    snapshot.dirtyChunkMeshes_.find(targetKey) !=
                                        snapshot.dirtyChunkMeshes_.end() ||
                                    built->second.lod != targetLod) {
                                    throw std::runtime_error("background mesh did not produce a valid chunk");
                                }
                                return AsyncMeshBuildResult{
                                    targetKey, sourceRevision, neighbourhoodRevisions,
                                    std::move(built->second)};
                            });
                    } catch (const std::system_error&) {
                        asyncMeshBuildDisabled_ = true;
                    }
                }
            }
        }

        pruneOutsideRadius();
        if (!asyncMeshBuildDisabled_ || pendingMeshBuild_.valid()) return;
        // If worker creation is unavailable, fall through to the legacy safe path.
    }

    const int centerChunkX=FloorDiv(centerWorldX,kChunkSize);
    const int centerChunkZ=FloorDiv(centerWorldZ,kChunkSize);
    using ChunkMeshData = ChunkMeshCache;

    std::vector<const Chunk*> selected;
    selected.reserve(chunks_.size());
    for (const auto& entry : chunks_) {
        const int cx=entry.first.first, cz=entry.first.second;
        if (radiusInChunks>=0 &&
            (std::abs(cx-centerChunkX)>radiusInChunks ||
             std::abs(cz-centerChunkZ)>radiusInChunks)) continue;

        selected.push_back(&entry.second);
    }
    // Prioritize the chunks around the camera first. A per-frame budget can then
    // spread the remaining dirty work over several frames without leaving nearby
    // terrain missing while distant chunks are being meshed.
    std::sort(selected.begin(), selected.end(), [&](const Chunk* a, const Chunk* b) {
        const int distanceA = std::max(std::abs(a->x - centerChunkX), std::abs(a->z - centerChunkZ));
        const int distanceB = std::max(std::abs(b->x - centerChunkX), std::abs(b->z - centerChunkZ));
        if (distanceA != distanceB) return distanceA < distanceB;
        if (a->x != b->x) return a->x < b->x;
        return a->z < b->z;
    });

    std::vector<ChunkMeshData> built(selected.size());
    std::vector<bool> needsBuild(selected.size(), false);
    for (std::size_t i = 0; i < selected.size(); ++i) {
        const Chunk& chunk = *selected[i];
        const int expectedLod = SelectChunkLod(chunk.x, chunk.z,
            centerChunkX, centerChunkZ, lodEnabled);
        const auto key = std::make_pair(chunk.x, chunk.z);
        const auto cached = chunkMeshCache_.find(key);
        needsBuild[i] = cached == chunkMeshCache_.end() ||
            dirtyChunkMeshes_.find(key) != dirtyChunkMeshes_.end() ||
            cached->second.lod != expectedLod;
    }
    if (meshBuildBudget > 0u) {
        std::size_t scheduled = 0u;
        for (std::size_t i = 0; i < needsBuild.size(); ++i) {
            if (!needsBuild[i]) continue;
            if (scheduled < meshBuildBudget) {
                ++scheduled;
            } else {
                needsBuild[i] = false;
            }
        }
    }

    // Snapshot only chunks that a scheduled mesh can read: the source chunk and
    // its four horizontal neighbours. Copying every loaded chunk on each render
    // pass caused avoidable RAM traffic on phones with a wider view distance.
    // Snapshots are immutable while workers run, so they never race live edits.
    constexpr std::size_t kNoSnapshot = std::numeric_limits<std::size_t>::max();
    std::set<std::pair<int, int>> requiredSnapshotKeys;
    for (std::size_t i = 0; i < selected.size(); ++i) {
        if (!needsBuild[i]) continue;
        const int cx = selected[i]->x;
        const int cz = selected[i]->z;
        requiredSnapshotKeys.insert({cx, cz});
        requiredSnapshotKeys.insert({cx - 1, cz});
        requiredSnapshotKeys.insert({cx + 1, cz});
        requiredSnapshotKeys.insert({cx, cz - 1});
        requiredSnapshotKeys.insert({cx, cz + 1});
    }

    std::vector<Chunk> snapshots;
    snapshots.reserve(requiredSnapshotKeys.size());
    std::map<std::pair<int, int>, std::size_t> snapshotIndices;
    for (const Chunk* chunk : selected) {
        const auto key = std::make_pair(chunk->x, chunk->z);
        if (requiredSnapshotKeys.find(key) == requiredSnapshotKeys.end()) continue;
        snapshotIndices.emplace(key, snapshots.size());
        snapshots.push_back(*chunk);
    }

    std::vector<std::size_t> selectedSnapshotIndices(selected.size(), kNoSnapshot);
    for (std::size_t i = 0; i < selected.size(); ++i) {
        if (!needsBuild[i]) continue;
        const auto key = std::make_pair(selected[i]->x, selected[i]->z);
        const auto snapshot = snapshotIndices.find(key);
        if (snapshot != snapshotIndices.end()) selectedSnapshotIndices[i] = snapshot->second;
    }

    // Neighbour queries outside the rendered radius behave as air. Inside it,
    // workers use only this reduced immutable source/halo snapshot set.
    const auto getMeshBlock = [&](int x,int y,int z) {
        if (y<0 || y>=kWorldHeight) return BlockId::Air;
        const int cx=FloorDiv(x,kChunkSize);
        const int cz=FloorDiv(z,kChunkSize);
        if (radiusInChunks>=0 &&
            (std::abs(cx-centerChunkX)>radiusInChunks ||
             std::abs(cz-centerChunkZ)>radiusInChunks)) return BlockId::Air;
        const auto snapshot = snapshotIndices.find({cx, cz});
        if (snapshot == snapshotIndices.end()) return BlockId::Air;
        const Chunk& source = snapshots[snapshot->second];
        return source.blocks[Index(PositiveMod(x,kChunkSize), y, PositiveMod(z,kChunkSize))];
    };
    static constexpr int neighborOffsets[6][3] = {
        {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}
    };
    static constexpr std::array<std::array<Vec3,4>,6> faces{{
        {{{1,0,0},{1,1,0},{1,1,1},{1,0,1}}},
        {{{0,0,1},{0,1,1},{0,1,0},{0,0,0}}},
        {{{0,1,1},{1,1,1},{1,1,0},{0,1,0}}},
        {{{0,0,0},{1,0,0},{1,0,1},{0,0,1}}},
        {{{1,0,1},{1,1,1},{0,1,1},{0,0,1}}},
        {{{0,0,0},{0,1,0},{1,1,0},{1,0,0}}}
    }};

    const auto buildOneChunk = [&](std::size_t index) {
        if (!needsBuild[index]) return;
        const Chunk& chunk=snapshots[selectedSnapshotIndices[index]];
        ChunkMeshData& result=built[index];
        const int baseX=chunk.x*kChunkSize, baseZ=chunk.z*kChunkSize;
        // Chunk boundaries remain GPU batching boundaries only; geometry and
        // face rules are identical at every camera distance.
        result.lod = SelectChunkLod(chunk.x, chunk.z,
            centerChunkX, centerChunkZ, lodEnabled);

        // Rust now owns the production greedy mesher for full opaque cubes.
        // C++ remains the fallback and still builds partial/cutout/transparent geometry.
        bool rustMesherSucceeded = false;
        // Reuse the 18 x world-height x 18 neighbour halo on the heap.
        // This buffer is about 61 KiB and should not live in the GL/worker stack.
        thread_local std::vector<std::uint16_t> rustHaloScratch;
        rustHaloScratch.resize(18u * kWorldHeight * 18u);
        auto& rustHalo = rustHaloScratch;
        std::set<std::uint16_t> usedBlockIds;
        for (int haloY = 0; haloY < kWorldHeight; ++haloY) {
            for (int haloZ = -1; haloZ <= kChunkSize; ++haloZ) {
                for (int haloX = -1; haloX <= kChunkSize; ++haloX) {
                    const BlockId block = getMeshBlock(baseX + haloX, haloY, baseZ + haloZ);
                    const std::uint16_t rawId = static_cast<std::uint16_t>(block);
                    const std::size_t haloIndex =
                        (static_cast<std::size_t>(haloY) * 18u + static_cast<std::size_t>(haloZ + 1)) * 18u +
                        static_cast<std::size_t>(haloX + 1);
                    rustHalo[haloIndex] = rawId;
                    if (rawId != static_cast<std::uint16_t>(BlockId::Air)) usedBlockIds.insert(rawId);
                }
            }
        }
        std::vector<MfRenderBlockInfo> rustDefinitions;
        rustDefinitions.reserve(usedBlockIds.size());
        for (const std::uint16_t rawId : usedBlockIds) {
            const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(rawId));
            if (definition == nullptr) continue;
            const bool opaqueCube = definition->shape == BlockShape::Cube &&
                (definition->flags & BlockOpaque) != 0u &&
                (definition->flags & (BlockTransparent | BlockFluid)) == 0u;
            rustDefinitions.push_back(MfRenderBlockInfo{
                rawId, static_cast<std::uint16_t>(opaqueCube ? 1u : 0u),
                definition->tileTop, definition->tileSide, definition->tileBottom
            });
        }
        MfRenderMeshBuffer rustMesh{};
        const std::uint8_t rustStatus = minefade_render_build_opaque_mesh(
            rustHalo.data(), rustHalo.size(), rustDefinitions.data(), rustDefinitions.size(),
            chunk.x, chunk.z, &rustMesh);
        if (rustStatus != 0u && rustMesh.length <= rustMesh.capacity &&
            (rustMesh.length == 0u || rustMesh.vertices != nullptr)) {
            static_assert(sizeof(WorldVertex) == sizeof(MfRenderVertex),
                          "Rust/C++ mesh vertex ABI must stay identical");
            result.opaque.resize(rustMesh.length);
            if (rustMesh.length != 0u) {
                std::memcpy(result.opaque.data(), rustMesh.vertices,
                            rustMesh.length * sizeof(WorldVertex));
            }
            rustMesherSucceeded = true;
        }
        minefade_render_free_mesh(&rustMesh);

        struct FaceCell { std::uint16_t tile{0}; bool visible{false}; };
        const auto coordinates = [&](int face,int slice,int u,int v) {
            if (face<=1) return std::array<int,3>{{slice,u,v}};
            if (face<=3) return std::array<int,3>{{u,slice,v}};
            return std::array<int,3>{{v,u,slice}};
        };

        if (!rustMesherSucceeded) {
        // Greedy meshing: all full opaque cube faces are merged into maximal
        // coplanar rectangles that share the same atlas tile and face lighting.
        // Local UVs repeat inside the atlas tile, so large surfaces keep their
        // pixel pattern instead of stretching one texel over an entire wall.
        for (int face=0;face<6;++face) {
            int sliceCount=0, maskU=0, maskV=0;
            switch(face) {
                case 0: case 1: sliceCount=kChunkSize; maskU=kWorldHeight; maskV=kChunkSize; break;
                case 2: case 3: sliceCount=kWorldHeight; maskU=kChunkSize; maskV=kChunkSize; break;
                default: sliceCount=kChunkSize; maskU=kWorldHeight; maskV=kChunkSize; break;
            }
            const std::size_t maskSize=static_cast<std::size_t>(maskU*maskV);
            std::vector<FaceCell> mask(maskSize);
            for (int slice=0;slice<sliceCount;++slice) {
                std::fill(mask.begin(),mask.end(),FaceCell{});
                for (int u=0;u<maskU;++u) {
                    for (int v=0;v<maskV;++v) {
                        const auto c=coordinates(face,slice,u,v);
                        const int lx=c[0], ly=c[1], lz=c[2];
                        const BlockId block=chunk.blocks[Index(lx,ly,lz)];
                        if (block==BlockId::Air) continue;
                        const BlockDefinition* def=GetBlockDefinition(block);
                        if (def==nullptr || def->shape!=BlockShape::Cube ||
                            (def->flags & BlockOpaque)==0u ||
                            (def->flags & (BlockTransparent|BlockFluid))!=0u) continue;
                        const int wx=baseX+lx, wz=baseZ+lz;
                        const BlockId neighbor=getMeshBlock(wx+neighborOffsets[face][0],
                            ly+neighborOffsets[face][1],wz+neighborOffsets[face][2]);
                        if (ShouldHideFace(block,neighbor)) continue;
                        FaceCell& cell=mask[static_cast<std::size_t>(u*maskV+v)];
                        cell.tile=TileForFace(*def,face);
                        cell.visible=true;
                    }
                }

                for (int u=0;u<maskU;++u) {
                    for (int v=0;v<maskV;++v) {
                        FaceCell& first=mask[static_cast<std::size_t>(u*maskV+v)];
                        if (!first.visible) continue;
                        const std::uint16_t tile=first.tile;
                        int width=1;
                        while (u+width<maskU) {
                            const FaceCell& next=mask[static_cast<std::size_t>((u+width)*maskV+v)];
                            if (!next.visible || next.tile!=tile) break;
                            ++width;
                        }
                        int height=1;
                        bool canGrow=true;
                        while (v+height<maskV && canGrow) {
                            for (int du=0;du<width;++du) {
                                const FaceCell& next=mask[static_cast<std::size_t>((u+du)*maskV+v+height)];
                                if (!next.visible || next.tile!=tile) { canGrow=false; break; }
                            }
                            if (canGrow) ++height;
                        }

                        const auto c=coordinates(face,slice,u,v);
                        Vec3 p0{};
                        Vec3 axisU{},axisV{};
                        switch(face) {
                            case 0:
                                p0={static_cast<float>(baseX+c[0]+1),static_cast<float>(c[1]),static_cast<float>(baseZ+c[2])};
                                axisU={0,1,0}; axisV={0,0,1}; break;
                            case 1:
                                p0={static_cast<float>(baseX+c[0]),static_cast<float>(c[1]),static_cast<float>(baseZ+c[2]+1)};
                                axisU={0,1,0}; axisV={0,0,-1}; break;
                            case 2:
                                p0={static_cast<float>(baseX+c[0]),static_cast<float>(c[1]+1),static_cast<float>(baseZ+c[2]+1)};
                                axisU={1,0,0}; axisV={0,0,-1}; break;
                            case 3:
                                p0={static_cast<float>(baseX+c[0]),static_cast<float>(c[1]),static_cast<float>(baseZ+c[2])};
                                axisU={1,0,0}; axisV={0,0,1}; break;
                            case 4:
                                p0={static_cast<float>(baseX+c[0]+1),static_cast<float>(c[1]),static_cast<float>(baseZ+c[2]+1)};
                                axisU={0,1,0}; axisV={-1,0,0}; break;
                            default:
                                p0={static_cast<float>(baseX+c[0]),static_cast<float>(c[1]),static_cast<float>(baseZ+c[2])};
                                axisU={0,1,0}; axisV={1,0,0}; break;
                        }
                        const Vec3 p1{p0.x+axisU.x*static_cast<float>(width),
                                      p0.y+axisU.y*static_cast<float>(width),
                                      p0.z+axisU.z*static_cast<float>(width)};
                        const Vec3 p3{p0.x+axisV.x*static_cast<float>(height),
                                      p0.y+axisV.y*static_cast<float>(height),
                                      p0.z+axisV.z*static_cast<float>(height)};
                        const Vec3 p2{p1.x+axisV.x*static_cast<float>(height),
                                      p1.y+axisV.y*static_cast<float>(height),
                                      p1.z+axisV.z*static_cast<float>(height)};
                        AddFace(result.opaque,{{p0,p1,p2,p3}},FaceShade(face),tile,
                                static_cast<float>(width),static_cast<float>(height));
                        for (int du=0;du<width;++du)
                            for (int dv=0;dv<height;++dv)
                                mask[static_cast<std::size_t>((u+du)*maskV+v+dv)].visible=false;
                    }
                }
            }
        }
        }

        // Non-cube geometry and transparent cube surfaces retain their original
        // block shapes. Distant chunks use cheaper silhouettes: tiny plants/thin
        // details disappear at LOD2 and compound shapes collapse to one cube.
        for (int y=0;y<kWorldHeight;++y) {
            for (int z=0;z<kChunkSize;++z) {
                for (int x=0;x<kChunkSize;++x) {
                    const BlockId block=chunk.blocks[Index(x,y,z)];
                    if (block==BlockId::Air) continue;
                    const BlockDefinition* def=GetBlockDefinition(block);
                    if (def==nullptr || def->shape==BlockShape::None) continue;
                    if (result.lod >= 1 && def->shape == BlockShape::CrossPlant) continue;
                    if (result.lod >= 2 && def->shape == BlockShape::Thin &&
                        IsLodDecorativeThin(*def)) continue;

                    const bool opaqueCube=def->shape==BlockShape::Cube &&
                        (def->flags&BlockOpaque)!=0u &&
                        (def->flags&(BlockTransparent|BlockFluid))==0u;
                    if (opaqueCube) continue;

                    const int wx=baseX+x, wz=baseZ+z;
                    const bool transparent=(def->flags&(BlockTransparent|BlockFluid))!=0u;
                    std::vector<WorldVertex>& destination=transparent
                        ? result.transparent : result.opaque;
                    if (def->shape!=BlockShape::Cube) {
                        AppendBlockShape(destination, wx, y, wz, block, *def, getMeshBlock);
                        continue;
                    }

                    for (int face=0;face<6;++face) {
                        const BlockId neighbor=getMeshBlock(wx+neighborOffsets[face][0],
                            y+neighborOffsets[face][1],wz+neighborOffsets[face][2]);
                        if (ShouldHideFace(block,neighbor)) continue;
                        std::array<Vec3,4> points{};
                        for (std::size_t i=0;i<4;++i) {
                            const Vec3& p=faces[static_cast<std::size_t>(face)][i];
                            points[i]={static_cast<float>(wx)+p.x,static_cast<float>(y)+p.y,
                                       static_cast<float>(wz)+p.z};
                        }
                        AddFace(destination,points,FaceShade(face),TileForFace(*def,face));
                    }
                }
            }
        }
    };

    // Up to two independent CPU workers build disjoint chunk meshes. The result
    // is merged in stable chunk order so VBO ranges stay deterministic.
    const std::size_t dirtyMeshCount=static_cast<std::size_t>(
        std::count(needsBuild.begin(),needsBuild.end(),true));
    const std::size_t workerCount=std::min(kMeshWorkerCount,dirtyMeshCount);
    if (workerCount<=1u) {
        for (std::size_t i=0;i<selected.size();++i) buildOneChunk(i);
    } else {
        std::vector<std::future<void>> jobs;
        jobs.reserve(workerCount);
        for (std::size_t worker=0;worker<workerCount;++worker) {
            jobs.push_back(std::async(std::launch::async,[&,worker,workerCount] {
                for (std::size_t i=worker;i<selected.size();i+=workerCount) buildOneChunk(i);
            }));
        }
        for (auto& job:jobs) job.get();
    }

    // Commit only newly built or invalidated meshes to the persistent per-chunk cache.
    // The revision advances only when this chunk's geometry actually changes. The
    // renderer uses it to retain GPU buffers for every unaffected chunk.
    for (std::size_t i = 0; i < selected.size(); ++i) {
        const auto key = std::make_pair(selected[i]->x, selected[i]->z);
        if (!needsBuild[i]) continue;
        // A future persistent scheduler may finish after a block edit. Never
        // publish a mesh from a snapshot older than the current chunk revision.
        if (selected[i]->revision != snapshots[selectedSnapshotIndices[i]].revision) {
            dirtyChunkMeshes_.insert(key);
            continue;
        }
        ChunkMeshData& fresh = built[i];
        fresh.minY = static_cast<float>(kWorldHeight);
        fresh.maxY = 0.0f;
        bool hasVertices = false;
        const auto includeBounds = [&](const std::vector<WorldVertex>& vertices) {
            for (const WorldVertex& vertex : vertices) {
                fresh.minY = std::min(fresh.minY, vertex.y);
                fresh.maxY = std::max(fresh.maxY, vertex.y);
                hasVertices = true;
            }
        };
        includeBounds(fresh.opaque);
        includeBounds(fresh.transparent);
        if (!hasVertices) fresh.minY = fresh.maxY = 0.0f;
        const auto previous = chunkMeshCache_.find(key);
        fresh.revision = previous == chunkMeshCache_.end() ? 1u : previous->second.revision + 1u;
        chunkMeshCache_[key] = std::move(fresh);
        dirtyChunkMeshes_.erase(key);
    }

    // Keep cached geometry bounded to the currently resident render radius.
    const auto pruneCachedMeshes = [&]() {
        if (radiusInChunks < 0) return;
        for (auto it = chunkMeshCache_.begin(); it != chunkMeshCache_.end();) {
            if (std::abs(it->first.first - centerChunkX) > radiusInChunks ||
                std::abs(it->first.second - centerChunkZ) > radiusInChunks) {
                it = chunkMeshCache_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = dirtyChunkMeshes_.begin(); it != dirtyChunkMeshes_.end();) {
            if (std::abs(it->first - centerChunkX) > radiusInChunks ||
                std::abs(it->second - centerChunkZ) > radiusInChunks) {
                it = dirtyChunkMeshes_.erase(it);
            } else {
                ++it;
            }
        }
    };
    pruneCachedMeshes();
    if (!collectMergedMesh) return;

    const std::size_t reserveChunks=selected.size();
    output.reserve(reserveChunks*7000u);
    if (transparentOutput!=nullptr) transparentOutput->reserve(reserveChunks*1200u);
    for (std::size_t i=0;i<selected.size();++i) {
        const auto cacheIt = chunkMeshCache_.find(
            std::make_pair(selected[i]->x, selected[i]->z));
        if (cacheIt == chunkMeshCache_.end()) continue;
        const ChunkMeshData& data = cacheIt->second;
        ChunkMeshRange range;
        range.chunkX=selected[i]->x;
        range.chunkZ=selected[i]->z;
        range.lodLevel=data.lod;
        range.revision=data.revision;
        range.minY=data.minY;
        range.maxY=data.maxY;
        range.opaqueFirst=output.size();
        output.insert(output.end(),data.opaque.begin(),data.opaque.end());
        if (transparentOutput!=nullptr) {
            range.opaqueCount=output.size()-range.opaqueFirst;
            range.transparentFirst=transparentOutput->size();
            transparentOutput->insert(transparentOutput->end(),data.transparent.begin(),data.transparent.end());
            range.transparentCount=transparentOutput->size()-range.transparentFirst;
        } else {
            output.insert(output.end(),data.transparent.begin(),data.transparent.end());
            range.opaqueCount=output.size()-range.opaqueFirst;
        }
        if (chunkRanges!=nullptr) chunkRanges->push_back(range);
    }
}

void VoxelWorld::GetChunkMeshViews(int centerWorldX, int centerWorldZ, int radiusInChunks,
                                   std::vector<ChunkMeshView>& output) const {
    output.clear();
    const int centerChunkX = FloorDiv(centerWorldX, kChunkSize);
    const int centerChunkZ = FloorDiv(centerWorldZ, kChunkSize);
    if (radiusInChunks >= 0) {
        const std::size_t side = static_cast<std::size_t>(radiusInChunks * 2 + 1);
        output.reserve(std::min(chunkMeshCache_.size(), side * side));
    } else {
        output.reserve(chunkMeshCache_.size());
    }
    for (const auto& entry : chunkMeshCache_) {
        const int chunkX = entry.first.first;
        const int chunkZ = entry.first.second;
        if (radiusInChunks >= 0 &&
            (std::abs(chunkX - centerChunkX) > radiusInChunks ||
             std::abs(chunkZ - centerChunkZ) > radiusInChunks)) continue;
        const ChunkMeshCache& mesh = entry.second;
        output.push_back({chunkX, chunkZ, mesh.lod, mesh.revision,
                          mesh.minY, mesh.maxY, &mesh.opaque, &mesh.transparent});
    }
    std::sort(output.begin(), output.end(), [centerChunkX, centerChunkZ](
        const ChunkMeshView& a, const ChunkMeshView& b) {
        const int da = std::max(std::abs(a.chunkX - centerChunkX),
                                std::abs(a.chunkZ - centerChunkZ));
        const int db = std::max(std::abs(b.chunkX - centerChunkX),
                                std::abs(b.chunkZ - centerChunkZ));
        if (da != db) return da < db;
        if (a.chunkX != b.chunkX) return a.chunkX < b.chunkX;
        return a.chunkZ < b.chunkZ;
    });
}

std::size_t VoxelWorld::CountNonAirBlocks() const {
    std::size_t total=0;for(const auto& pair:chunks_)for(BlockId id:pair.second.blocks)if(id!=BlockId::Air)++total;return total;
}

std::size_t VoxelWorld::ChunkCount() const {
    std::size_t total = chunks_.size();
    for (const auto& entry : storedChunkOffsets_) {
        if (chunks_.find(entry.first) == chunks_.end()) ++total;
    }
    return total;
}

void VoxelWorld::PruneResidentChunks(int centerWorldX, int centerWorldZ, int radiusInChunks) {
    radiusInChunks = std::clamp(radiusInChunks, 0, 18);
    const int centerChunkX = FloorDiv(centerWorldX, kChunkSize);
    const int centerChunkZ = FloorDiv(centerWorldZ, kChunkSize);
    for (auto it = chunks_.begin(); it != chunks_.end();) {
        const auto key = it->first;
        const bool outside = std::abs(key.first - centerChunkX) > radiusInChunks ||
                             std::abs(key.second - centerChunkZ) > radiusInChunks;
        if (outside && storedChunkOffsets_.find(key) != storedChunkOffsets_.end()) {
            it = chunks_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = chunkMeshCache_.begin(); it != chunkMeshCache_.end();) {
        const auto key = it->first;
        if (std::abs(key.first - centerChunkX) > radiusInChunks ||
            std::abs(key.second - centerChunkZ) > radiusInChunks) {
            it = chunkMeshCache_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = dirtyChunkMeshes_.begin(); it != dirtyChunkMeshes_.end();) {
        if (std::abs(it->first - centerChunkX) > radiusInChunks ||
            std::abs(it->second - centerChunkZ) > radiusInChunks) {
            it = dirtyChunkMeshes_.erase(it);
        } else {
            ++it;
        }
    }
}

std::size_t VoxelWorld::ChunkStorageBytes() const noexcept {
    if (chunks_.size() > std::numeric_limits<std::size_t>::max() /
            (kChunkVolume * sizeof(BlockId))) {
        return std::numeric_limits<std::size_t>::max();
    }
    return chunks_.size() * kChunkVolume * sizeof(BlockId);
}

std::size_t VoxelWorld::MeshCacheMemoryBytes() const noexcept {
    std::size_t total = 0u;
    const auto addBytes = [&total](std::size_t count, std::size_t elementSize) {
        if (count > (std::numeric_limits<std::size_t>::max() - total) / elementSize) {
            total = std::numeric_limits<std::size_t>::max();
            return;
        }
        total += count * elementSize;
    };
    for (const auto& entry : chunkMeshCache_) {
        addBytes(entry.second.opaque.capacity(), sizeof(WorldVertex));
        addBytes(entry.second.transparent.capacity(), sizeof(WorldVertex));
    }
    return total;
}

std::vector<UsedModBlockId> VoxelWorld::UsedModBlocks() const {
    std::map<std::uint16_t, std::string> used;
    const auto collect = [&used](const auto& blocks) {
        for (BlockId block : blocks) {
            const BlockDefinition* definition = GetBlockDefinition(block);
            if (definition == nullptr || definition->key == nullptr) continue;
            const std::string_view key(definition->key);
            if (key.find(':') == std::string_view::npos) continue;
            used.emplace(static_cast<std::uint16_t>(definition->id), std::string(key));
        }
    };
    for (const auto& entry : chunks_) collect(entry.second.blocks);

    if (!storedChunkOffsets_.empty() && !storagePath_.empty()) {
        std::ifstream file(storagePath_, std::ios::binary);
        std::vector<BlockId> blocks(kChunkVolume);
        if (file) {
            for (const auto& entry : storedChunkOffsets_) {
                if (chunks_.find(entry.first) != chunks_.end()) continue;
                file.clear();
                file.seekg(static_cast<std::streamoff>(entry.second), std::ios::beg);
                if (!file.read(reinterpret_cast<char*>(blocks.data()),
                        static_cast<std::streamsize>(blocks.size() * sizeof(BlockId)))) continue;
                collect(blocks);
            }
        }
    }
    std::vector<UsedModBlockId> result;
    result.reserve(used.size());
    for (const auto& entry : used) result.push_back({entry.first, entry.second});
    return result;
}

bool VoxelWorld::Save(const std::string& filePath, const Vec3& playerPosition,
                       const std::array<std::uint32_t,36>& inventory) {
    if (!std::isfinite(playerPosition.x) || !std::isfinite(playerPosition.y) ||
        !std::isfinite(playerPosition.z) ||
        std::abs(playerPosition.x) > kMaxSavedPlayerXZ ||
        std::abs(playerPosition.z) > kMaxSavedPlayerXZ ||
        playerPosition.y < -kMaxSavedPlayerY || playerPosition.y > kMaxSavedPlayerY)
        return false;

    std::set<std::pair<int, int>> allKeys;
    for (const auto& entry : chunks_) allKeys.insert(entry.first);
    for (const auto& entry : storedChunkOffsets_) allKeys.insert(entry.first);
    if (allKeys.size() > kMaxSavedChunks) return false;
    for (const auto& key : allKeys) {
        if (key.first < -kMaxSavedChunkCoordinate || key.first > kMaxSavedChunkCoordinate ||
            key.second < -kMaxSavedChunkCoordinate || key.second > kMaxSavedChunkCoordinate)
            return false;
    }

    try {
        std::ifstream storedFile;
        bool needsStoredFile = false;
        for (const auto& key : allKeys) {
            if (chunks_.find(key) == chunks_.end()) { needsStoredFile = true; break; }
        }
        if (needsStoredFile) {
            if (storagePath_.empty()) return false;
            storedFile.open(storagePath_, std::ios::binary);
            if (!storedFile) return false;
        }

        const std::filesystem::path path(filePath);
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
        const std::filesystem::path temp = path.string() + ".tmp";
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file) return false;

        constexpr char magic[8] = {'M','F','V','O','X','0','0','4'};
        const std::uint32_t count = static_cast<std::uint32_t>(allKeys.size());
        file.write(magic, sizeof(magic));
        file.write(reinterpret_cast<const char*>(&seed_), sizeof(seed_));
        file.write(reinterpret_cast<const char*>(&generationVersion_), sizeof(generationVersion_));
        file.write(reinterpret_cast<const char*>(&playerPosition), sizeof(playerPosition));
        file.write(reinterpret_cast<const char*>(inventory.data()),
                   static_cast<std::streamsize>(inventory.size() * sizeof(inventory[0])));
        file.write(reinterpret_cast<const char*>(&count), sizeof(count));

        std::vector<BlockId> storedBlocks(kChunkVolume);
        std::map<std::pair<int, int>, std::uint64_t> newOffsets;
        const auto blockBytes = static_cast<std::streamsize>(kChunkVolume * sizeof(BlockId));
        for (const auto& key : allKeys) {
            file.write(reinterpret_cast<const char*>(&key.first), sizeof(key.first));
            file.write(reinterpret_cast<const char*>(&key.second), sizeof(key.second));
            const std::streampos dataPosition = file.tellp();
            if (dataPosition < 0) { file.close(); std::filesystem::remove(temp); return false; }
            const std::uint64_t offset = static_cast<std::uint64_t>(static_cast<std::streamoff>(dataPosition));
            const auto resident = chunks_.find(key);
            if (resident != chunks_.end()) {
                file.write(reinterpret_cast<const char*>(resident->second.blocks.data()), blockBytes);
            } else {
                const auto oldOffset = storedChunkOffsets_.find(key);
                if (oldOffset == storedChunkOffsets_.end() || !storedFile) {
                    file.close(); std::filesystem::remove(temp); return false;
                }
                storedFile.clear();
                storedFile.seekg(static_cast<std::streamoff>(oldOffset->second), std::ios::beg);
                if (!storedFile.read(reinterpret_cast<char*>(storedBlocks.data()), blockBytes)) {
                    file.close(); std::filesystem::remove(temp); return false;
                }
                file.write(reinterpret_cast<const char*>(storedBlocks.data()), blockBytes);
            }
            if (!file) { file.close(); std::filesystem::remove(temp); return false; }
            newOffsets.emplace(key, offset);
        }

        file.flush();
        if (!file) { file.close(); std::filesystem::remove(temp); return false; }
        file.close();
        if (storedFile.is_open()) storedFile.close();

        // Flush the completed temporary save before atomically replacing the
        // previous world. This narrows the crash window after a successful save.
        const int tempFd = ::open(temp.c_str(), O_RDONLY | O_CLOEXEC);
        if (tempFd < 0) { std::filesystem::remove(temp); return false; }
        const int syncResult = ::fsync(tempFd);
        const int closeResult = ::close(tempFd);
        if (syncResult != 0 || closeResult != 0) {
            std::filesystem::remove(temp);
            return false;
        }

        std::error_code ec;
        std::filesystem::rename(temp, path, ec);
        if (ec) {
            ec.clear();
            const std::filesystem::path backup = path.string() + ".bak";
            std::filesystem::remove(backup, ec);
            if (ec) { std::filesystem::remove(temp); return false; }
            ec.clear();
            const bool hadOriginal = std::filesystem::exists(path, ec) && !ec;
            if (ec) { std::filesystem::remove(temp); return false; }
            if (hadOriginal) {
                std::filesystem::rename(path, backup, ec);
                if (ec) { std::filesystem::remove(temp); return false; }
            }
            std::filesystem::rename(temp, path, ec);
            if (ec) {
                if (hadOriginal) {
                    std::error_code restoreError;
                    std::filesystem::rename(backup, path, restoreError);
                }
                std::filesystem::remove(temp);
                return false;
            }
            if (hadOriginal) {
                std::error_code cleanupError;
                std::filesystem::remove(backup, cleanupError);
            }
        }

        // Persist the directory entry where supported. The save file itself
        // has already been fsynced; directory sync protects the rename metadata.
        const std::filesystem::path parent = path.has_parent_path()
            ? path.parent_path() : std::filesystem::path(".");
        const int directoryFd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (directoryFd >= 0) {
            (void)::fsync(directoryFd);
            (void)::close(directoryFd);
        }

        // Commit the new offsets only after the replacement file is in place.
        storagePath_ = filePath;
        storedChunkOffsets_ = std::move(newOffsets);
        return true;
    } catch (...) {
        return false;
    }
}

bool VoxelWorld::Load(const std::string& filePath, Vec3& playerPosition,
                       std::array<std::uint32_t,36>& inventory) {
    DiscardPendingMeshBuild();
    WaitForChunkGeneration();
    generationQueue_.clear();
    queuedChunks_.clear();
    generationWindowValid_ = false;
    std::error_code sizeError;
    const std::uintmax_t savedBytes = std::filesystem::file_size(filePath, sizeError);
    constexpr std::uintmax_t maxSaveBytes =
        8u + sizeof(std::uint32_t) * 2u + sizeof(Vec3) +
        sizeof(std::uint32_t) * 36u + sizeof(std::uint32_t) +
        static_cast<std::uintmax_t>(kMaxSavedChunks) *
            (sizeof(int) * 2u + kChunkVolume * sizeof(BlockId));
    if (sizeError || savedBytes < 8u + sizeof(std::uint32_t) || savedBytes > maxSaveBytes)
        return false;

    std::ifstream file(filePath, std::ios::binary);
    if (!file) return false;
    char magic[8]{};
    file.read(magic, sizeof(magic));
    if (!file) return false;
    const bool legacy = std::memcmp(magic, "MFVOX001", 8) == 0;
    const bool version2 = std::memcmp(magic, "MFVOX002", 8) == 0;
    const bool version3 = std::memcmp(magic, "MFVOX003", 8) == 0;
    const bool version4 = std::memcmp(magic, "MFVOX004", 8) == 0;
    if (!legacy && !version2 && !version3 && !version4) return false;

    std::uint32_t loadedSeed = 0;
    std::uint32_t loadedGenerationVersion = 1u;
    std::uint32_t count = 0;
    Vec3 loadedPlayer{};
    std::array<std::uint32_t,36> loadedInventory{};
    file.read(reinterpret_cast<char*>(&loadedSeed), sizeof(loadedSeed));
    if (version4)
        file.read(reinterpret_cast<char*>(&loadedGenerationVersion), sizeof(loadedGenerationVersion));
    file.read(reinterpret_cast<char*>(&loadedPlayer), sizeof(loadedPlayer));

    if (legacy) {
        std::array<std::uint16_t,9> old{};
        file.read(reinterpret_cast<char*>(old.data()), static_cast<std::streamsize>(sizeof(old)));
        for (std::size_t i = 0; i < old.size(); ++i) {
            const std::uint16_t oldId = old[i] / 1000u;
            const std::uint16_t amount = old[i] % 1000u;
            loadedInventory[i] =
                static_cast<std::uint32_t>(RemapLegacyInventoryId(oldId)) * 1000u + amount;
        }
    } else if (version2) {
        std::array<std::uint32_t,9> old{};
        file.read(reinterpret_cast<char*>(old.data()), static_cast<std::streamsize>(sizeof(old)));
        std::copy(old.begin(), old.end(), loadedInventory.begin());
    } else {
        file.read(reinterpret_cast<char*>(loadedInventory.data()),
                  static_cast<std::streamsize>(sizeof(loadedInventory)));
    }
    file.read(reinterpret_cast<char*>(&count), sizeof(count));
    if (!file || count > kMaxSavedChunks || loadedGenerationVersion == 0u ||
        loadedGenerationVersion > kCurrentGenerationVersion ||
        !std::isfinite(loadedPlayer.x) || !std::isfinite(loadedPlayer.y) ||
        !std::isfinite(loadedPlayer.z) ||
        std::abs(loadedPlayer.x) > kMaxSavedPlayerXZ ||
        std::abs(loadedPlayer.z) > kMaxSavedPlayerXZ ||
        loadedPlayer.y < -kMaxSavedPlayerY || loadedPlayer.y > kMaxSavedPlayerY)
        return false;

    std::map<std::pair<int,int>,Chunk> loadedChunks;
    std::map<std::pair<int,int>,std::uint64_t> loadedOffsets;
    constexpr std::streamoff chunkDataBytes =
        static_cast<std::streamoff>(kChunkVolume * sizeof(BlockId));
    for (std::uint32_t i = 0; i < count; ++i) {
        int chunkX = 0;
        int chunkZ = 0;
        file.read(reinterpret_cast<char*>(&chunkX), sizeof(chunkX));
        file.read(reinterpret_cast<char*>(&chunkZ), sizeof(chunkZ));
        if (!file || chunkX < -kMaxSavedChunkCoordinate ||
            chunkX > kMaxSavedChunkCoordinate ||
            chunkZ < -kMaxSavedChunkCoordinate || chunkZ > kMaxSavedChunkCoordinate)
            return false;
        const auto key = std::make_pair(chunkX, chunkZ);

        if (legacy) {
            // MFVOX001 used one-byte block IDs and a legacy ID remap. Convert
            // those worlds eagerly; all modern formats can be loaded lazily.
            Chunk chunk;
            chunk.x = chunkX;
            chunk.z = chunkZ;
            // Legacy conversion also uses heap storage; avoid a 24 KiB stack array on world entry.
            std::vector<std::uint8_t> oldBlocks(kChunkVolume, std::uint8_t{0});
            file.read(reinterpret_cast<char*>(oldBlocks.data()),
                      static_cast<std::streamsize>(oldBlocks.size()));
            if (!file) return false;
            for (std::size_t n = 0; n < oldBlocks.size(); ++n)
                chunk.blocks[n] = static_cast<BlockId>(RemapLegacyBlock(oldBlocks[n]));
            if (!loadedChunks.emplace(key, std::move(chunk)).second) return false;
        } else {
            const std::streampos dataPosition = file.tellg();
            if (dataPosition < 0) return false;
            const std::uint64_t offset = static_cast<std::uint64_t>(static_cast<std::streamoff>(dataPosition));
            if (!loadedOffsets.emplace(key, offset).second) return false;
            file.seekg(chunkDataBytes, std::ios::cur);
            if (!file) return false;
        }
    }
    if (file.peek() != std::char_traits<char>::eof()) return false;

    for (std::uint32_t& encoded : loadedInventory) {
        if (encoded == 0u) continue;
        const std::uint32_t itemId = encoded / 1000u;
        const std::uint32_t quantity = encoded % 1000u;
        const BlockDefinition* definition = GetBlockDefinition(static_cast<BlockId>(itemId));
        if (itemId == 0u || quantity == 0u || quantity > 99u ||
            (definition == nullptr && itemId < static_cast<std::uint32_t>(BlockId::Count)) ||
            (definition != nullptr && definition->stackLimit > 0u &&
             quantity > definition->stackLimit)) {
            encoded = 0u;
        }
    }

    seed_ = loadedSeed;
    // Keep the generator recorded by old worlds. Their saved voxels remain intact,
    // and any not-yet-generated chunks use the same terrain algorithm to avoid seams.
    generationVersion_ = loadedGenerationVersion;
    storagePath_ = filePath;
    chunks_ = std::move(loadedChunks);
    storedChunkOffsets_ = std::move(loadedOffsets);
    chunkMeshCache_.clear();
    dirtyChunkMeshes_.clear();
    playerPosition = loadedPlayer;
    inventory = loadedInventory;
    return true;
}

bool VoxelWorld::HasPendingMeshBuild(int centerWorldX, int centerWorldZ,
                                     int radiusInChunks, bool lodEnabled) const {
    const int centerChunkX = FloorDiv(centerWorldX, kChunkSize);
    const int centerChunkZ = FloorDiv(centerWorldZ, kChunkSize);
    for (const auto& entry : chunks_) {
        const int cx = entry.first.first;
        const int cz = entry.first.second;
        if (radiusInChunks >= 0 &&
            (std::abs(cx - centerChunkX) > radiusInChunks ||
             std::abs(cz - centerChunkZ) > radiusInChunks)) continue;
        const int expectedLod = SelectChunkLod(cx, cz,
            centerChunkX, centerChunkZ, lodEnabled);
        const auto key = std::make_pair(cx, cz);
        const auto cached = chunkMeshCache_.find(key);
        if (cached == chunkMeshCache_.end() ||
            dirtyChunkMeshes_.find(key) != dirtyChunkMeshes_.end() ||
            cached->second.lod != expectedLod) return true;
    }
    return false;
}

void AppendCube(std::vector<WorldVertex>& output,const Vec3& center,const Vec3& half,const std::array<float,3>& color) {
    const float x0=center.x-half.x,x1=center.x+half.x,y0=center.y-half.y,y1=center.y+half.y,z0=center.z-half.z,z1=center.z+half.z;
    const auto def=GetBlockDefinition(BlockId::Stone);if(def==nullptr)return;
    AppendBox(output,x0,y0,z0,x1,y1,z1,*def);
    if(color[0]<0.999f||color[1]<0.999f||color[2]<0.999f) {
        // Legacy entity tint is retained as a post-process over just-appended vertices.
        const std::size_t begin=output.size()>=36u?output.size()-36u:0u;
        for(std::size_t i=begin;i<output.size();++i){output[i].r*=color[0];output[i].g*=color[1];output[i].b*=color[2];}
    }
}

void AppendTexturedBlockCube(std::vector<WorldVertex>& output,BlockId block,
                             const Vec3& center,const Vec3& half) {
    const BlockDefinition* definition=GetBlockDefinition(block);
    if(definition==nullptr||definition->shape==BlockShape::None)return;
    const float x0=center.x-half.x,x1=center.x+half.x;
    const float y0=center.y-half.y,y1=center.y+half.y;
    const float z0=center.z-half.z,z1=center.z+half.z;
    if(definition->shape==BlockShape::CrossPlant) {
        AppendCrossPlant(output,x0,y0,z0,*definition);
        return;
    }
    // Item meshes use the exact top/side/bottom atlas cells of their block.
    // A compact cube keeps the held/dropped representation inexpensive.
    AppendBox(output,x0,y0,z0,x1,y1,z1,*definition);
}

void AppendAnimatedTexturedBlockCube(std::vector<WorldVertex>& output,BlockId block,
                                     const Vec3& center,const Vec3& half,
                                     float yawRadians,float verticalOffset) {
    std::vector<WorldVertex> local;
    local.reserve(36u);
    Vec3 animatedCenter=center;
    animatedCenter.y+=verticalOffset;
    AppendTexturedBlockCube(local,block,animatedCenter,half);
    const float cosine=std::cos(yawRadians);
    const float sine=std::sin(yawRadians);
    for(WorldVertex& vertex:local) {
        const float x=vertex.x-animatedCenter.x;
        const float z=vertex.z-animatedCenter.z;
        vertex.x=animatedCenter.x+x*cosine+z*sine;
        vertex.z=animatedCenter.z-x*sine+z*cosine;
        const float nx=vertex.nx, nz=vertex.nz;
        vertex.nx=nx*cosine+nz*sine;
        vertex.nz=-nx*sine+nz*cosine;
    }
    output.insert(output.end(),local.begin(),local.end());
}

} // namespace minefade
