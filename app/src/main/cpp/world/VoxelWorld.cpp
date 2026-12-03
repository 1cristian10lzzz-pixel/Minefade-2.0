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
#include <limits>
#include <set>
#include <system_error>
#include <stdexcept>
#include <utility>

namespace minefade {
namespace {
constexpr float kEpsilon = 0.0001f;
constexpr std::uint32_t kMaxSavedChunks = 4096u;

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
    const auto appendDouble = [&out,tile=def.tileSide](Vec3 a,Vec3 b,Vec3 c,Vec3 d) {
        const Vec3 n=Normalize(Cross(Subtract(b,a),Subtract(c,a)));
        const std::array<Vec3,4> p{{a,b,c,d}};
        const std::array<std::array<float,2>,4> uv{{{{0,0}},{{1,0}},{{1,1}},{{0,1}}}};
        constexpr int order[6]={0,1,2,0,2,3};
        for (int i:order) {
            const auto j=static_cast<std::size_t>(i); const auto& q=p[j];
            out.push_back({q.x,q.y,q.z,n.x,n.y,n.z,1,1,1,uv[j][0],uv[j][1],static_cast<float>(tile)});
        }
        constexpr int backOrder[6]={0,2,1,0,3,2};
        for (int i:backOrder) {
            const auto j=static_cast<std::size_t>(i); const auto& q=p[j];
            out.push_back({q.x,q.y,q.z,-n.x,-n.y,-n.z,1,1,1,uv[j][0],uv[j][1],static_cast<float>(tile)});
        }
    };
    const float a=0.12f,b=0.88f;
    appendDouble({x+a,y,z+a},{x+a,y+0.9f,z+a},{x+b,y+0.9f,z+b},{x+b,y,z+b});
    appendDouble({x+b,y,z+a},{x+b,y+0.9f,z+a},{x+a,y+0.9f,z+b},{x+a,y,z+b});
}

struct LocalShapeBox {
    float x0, y0, z0, x1, y1, z1;
};

std::size_t GetOcclusionBoxes(const BlockDefinition& def,
                              std::array<LocalShapeBox, 8>& boxes) {
    const std::string_view key(def.key == nullptr ? "" : def.key);
    const auto add = [&boxes](float x0, float y0, float z0,
                              float x1, float y1, float z1, std::size_t& count) {
        if (count < boxes.size()) boxes[count++] = {x0, y0, z0, x1, y1, z1};
    };
    std::size_t count = 0u;
    switch (def.shape) {
        case BlockShape::Slab:
            add(0,0,0,1,0.5f,1,count);
            break;
        case BlockShape::Stairs:
            add(0,0,0,1,0.5f,1,count);
            add(0,0.5f,0.5f,1,1,1,count);
            break;
        case BlockShape::Thin:
            if (key == "bamboo" || key == "end_rod")
                add(0.39f,0,0.39f,0.61f,1,0.61f,count);
            else if (key == "waterlily")
                add(0.04f,0.02f,0.04f,0.96f,0.10f,0.96f,count);
            else if (key.find("torch") != std::string_view::npos)
                add(0.42f,0,0.42f,0.58f,0.72f,0.58f,count);
            else if (key.find("rail") != std::string_view::npos ||
                     key.find("carpet") != std::string_view::npos ||
                     key.find("snow_layer") != std::string_view::npos ||
                     key.find("pressure_plate") != std::string_view::npos)
                add(0.03f,0,0.03f,0.97f,0.10f,0.97f,count);
            else if (key.find("ladder") != std::string_view::npos ||
                     key.find("vine") != std::string_view::npos)
                add(0.04f,0.04f,0.90f,0.96f,0.96f,1,count);
            else
                add(0.15f,0.15f,0.15f,0.85f,0.30f,0.85f,count);
            break;
        case BlockShape::Pane:
            add(0.43f,0,0,0.57f,1,1,count);
            add(0,0,0.43f,1,1,0.57f,count);
            break;
        case BlockShape::Fence:
            add(0.38f,0,0.38f,0.62f,1,0.62f,count);
            add(0.10f,0.30f,0.43f,0.90f,0.42f,0.57f,count);
            add(0.10f,0.62f,0.43f,0.90f,0.74f,0.57f,count);
            add(0.43f,0.30f,0.10f,0.57f,0.42f,0.90f,count);
            add(0.43f,0.62f,0.10f,0.57f,0.74f,0.90f,count);
            break;
        case BlockShape::Door:
            add(0.03f,0,0.88f,0.97f,1,1,count);
            break;
        case BlockShape::Trapdoor:
            add(0,0.82f,0,1,1,1,count);
            break;
        case BlockShape::Scaffolding:
            add(0.06f,0,0.06f,0.18f,1,0.18f,count);
            add(0.82f,0,0.06f,0.94f,1,0.18f,count);
            add(0.06f,0,0.82f,0.18f,1,0.94f,count);
            add(0.82f,0,0.82f,0.94f,1,0.94f,count);
            add(0.12f,0.78f,0.12f,0.88f,0.90f,0.88f,count);
            break;
        default:
            break;
    }
    return count;
}

bool ShapeCoversBoundary(const BlockDefinition& def, int face,
                         const std::array<float,3>& point) {
    if ((def.flags & BlockOpaque) == 0u ||
        (def.flags & (BlockTransparent | BlockFluid)) != 0u ||
        def.shape == BlockShape::Cube || def.shape == BlockShape::None ||
        def.shape == BlockShape::CrossPlant || def.shape == BlockShape::Fluid) return false;
    std::array<LocalShapeBox,8> boxes{};
    const std::size_t count = GetOcclusionBoxes(def, boxes);
    constexpr float epsilon = 0.0001f;
    for (std::size_t i=0; i<count; ++i) {
        const LocalShapeBox& b = boxes[i];
        bool touches = false, inside = false;
        switch (face) {
            case 0: touches = b.x1 >= 1.0f-epsilon;
                     inside = point[1] >= b.y0-epsilon && point[1] <= b.y1+epsilon &&
                              point[2] >= b.z0-epsilon && point[2] <= b.z1+epsilon; break;
            case 1: touches = b.x0 <= epsilon;
                     inside = point[1] >= b.y0-epsilon && point[1] <= b.y1+epsilon &&
                              point[2] >= b.z0-epsilon && point[2] <= b.z1+epsilon; break;
            case 2: touches = b.y1 >= 1.0f-epsilon;
                     inside = point[0] >= b.x0-epsilon && point[0] <= b.x1+epsilon &&
                              point[2] >= b.z0-epsilon && point[2] <= b.z1+epsilon; break;
            case 3: touches = b.y0 <= epsilon;
                     inside = point[0] >= b.x0-epsilon && point[0] <= b.x1+epsilon &&
                              point[2] >= b.z0-epsilon && point[2] <= b.z1+epsilon; break;
            case 4: touches = b.z1 >= 1.0f-epsilon;
                     inside = point[0] >= b.x0-epsilon && point[0] <= b.x1+epsilon &&
                              point[1] >= b.y0-epsilon && point[1] <= b.y1+epsilon; break;
            default: touches = b.z0 <= epsilon;
                     inside = point[0] >= b.x0-epsilon && point[0] <= b.x1+epsilon &&
                              point[1] >= b.y0-epsilon && point[1] <= b.y1+epsilon; break;
        }
        if (touches && inside) return true;
    }
    return false;
}

void AddFaceWithUv(std::vector<WorldVertex>& out, const std::array<Vec3,4>& points,
                   const std::array<float,3>& shade, std::uint16_t tile,
                   float u0, float v0, float u1, float v1) {
    const Vec3 normal = Normalize(Cross(Subtract(points[1], points[0]),
                                        Subtract(points[2], points[0])));
    const std::array<std::array<float,2>,4> uv{{
        {{u0,v0}},{{u1,v0}},{{u1,v1}},{{u0,v1}}
    }};
    constexpr int order[6] = {0,1,2,0,2,3};
    for (int index : order) {
        const std::size_t i = static_cast<std::size_t>(index);
        const Vec3& p = points[i];
        out.push_back({p.x,p.y,p.z,normal.x,normal.y,normal.z,
                       shade[0],shade[1],shade[2],uv[i][0],uv[i][1],
                       static_cast<float>(tile)});
    }
}

template <typename GetBlock>
void AppendBoxWithNeighborOcclusion(std::vector<WorldVertex>& out,
                                    float x0,float y0,float z0,float x1,float y1,float z1,
                                    const BlockDefinition& def, BlockId currentBlock,
                                    int cellX,int cellY,int cellZ,std::uint8_t faceMask,
                                    GetBlock&& getBlock) {
    static constexpr std::array<std::array<Vec3,4>,6> faces{{
        {{{1,0,0},{1,1,0},{1,1,1},{1,0,1}}},
        {{{0,0,1},{0,1,1},{0,1,0},{0,0,0}}},
        {{{0,1,1},{1,1,1},{1,1,0},{0,1,0}}},
        {{{0,0,0},{1,0,0},{1,0,1},{0,0,1}}},
        {{{1,0,1},{1,1,1},{0,1,1},{0,0,1}}},
        {{{0,0,0},{0,1,0},{1,1,0},{1,0,0}}}
    }};
    constexpr int grid = 8;
    const float fx=static_cast<float>(cellX), fy=static_cast<float>(cellY), fz=static_cast<float>(cellZ);
    for (int face=0; face<6; ++face) {
        if ((faceMask & static_cast<std::uint8_t>(1u << static_cast<unsigned int>(face))) == 0u) continue;
        std::array<Vec3,4> points{};
        for (std::size_t i=0; i<4; ++i) {
            const Vec3& p=faces[static_cast<std::size_t>(face)][i];
            points[i]={x0+(x1-x0)*p.x,y0+(y1-y0)*p.y,z0+(z1-z0)*p.z};
        }

        const bool onBoundary =
            (face==0 && std::abs(x1-(fx+1.0f))<kEpsilon) ||
            (face==1 && std::abs(x0-fx)<kEpsilon) ||
            (face==2 && std::abs(y1-(fy+1.0f))<kEpsilon) ||
            (face==3 && std::abs(y0-fy)<kEpsilon) ||
            (face==4 && std::abs(z1-(fz+1.0f))<kEpsilon) ||
            (face==5 && std::abs(z0-fz)<kEpsilon);
        const int nx=cellX + (face==0 ? 1 : face==1 ? -1 : 0);
        const int ny=cellY + (face==2 ? 1 : face==3 ? -1 : 0);
        const int nz=cellZ + (face==4 ? 1 : face==5 ? -1 : 0);
        const BlockId neighbor = onBoundary ? getBlock(nx,ny,nz) : BlockId::Air;
        if (onBoundary && ShouldHideFace(currentBlock,neighbor)) continue;

        const BlockDefinition* neighborDef = onBoundary ? GetBlockDefinition(neighbor) : nullptr;
        const bool canPartiallyOcclude = neighborDef != nullptr &&
            (neighborDef->flags & BlockOpaque) != 0u &&
            (neighborDef->flags & (BlockTransparent | BlockFluid)) == 0u &&
            neighborDef->shape != BlockShape::Cube &&
            neighborDef->shape != BlockShape::None;

        std::array<float,3> shade=FaceShade(face);
        if ((def.flags & BlockFluid) != 0u) {
            const bool lava=std::string_view(def.key).find("lava")!=std::string_view::npos;
            shade=lava ? std::array<float,3>{-2.0f,0.0f,0.0f}
                       : std::array<float,3>{-1.0f,0.0f,0.0f};
        }
        if (!canPartiallyOcclude) {
            AddFace(out,points,shade,TileForFace(def,face));
            continue;
        }

        bool anyOccluded=false;
        auto pointAt = [&](float u,float v) {
            const Vec3& p0=points[0]; const Vec3& p1=points[1];
            const Vec3& p2=points[2]; const Vec3& p3=points[3];
            const float a=(1.0f-u)*(1.0f-v), b=u*(1.0f-v), cc=u*v, d=(1.0f-u)*v;
            return Vec3{p0.x*a+p1.x*b+p2.x*cc+p3.x*d,
                        p0.y*a+p1.y*b+p2.y*cc+p3.y*d,
                        p0.z*a+p1.z*b+p2.z*cc+p3.z*d};
        };
        std::uint64_t occludedMask=0u;
        for (int gy=0; gy<grid; ++gy) for (int gx=0; gx<grid; ++gx) {
            const Vec3 sample=pointAt((static_cast<float>(gx)+0.5f)/grid,
                                      (static_cast<float>(gy)+0.5f)/grid);
            const std::array<float,3> local{{sample.x-fx,sample.y-fy,sample.z-fz}};
            if (ShapeCoversBoundary(*neighborDef,face^1,local)) {
                const unsigned int bit=static_cast<unsigned int>(gy*grid+gx);
                occludedMask |= (std::uint64_t{1} << bit);
                anyOccluded=true;
            }
        }
        if (!anyOccluded) {
            AddFace(out,points,shade,TileForFace(def,face));
            continue;
        }
        for (int gy=0; gy<grid; ++gy) for (int gx=0; gx<grid; ++gx) {
            const unsigned int bit=static_cast<unsigned int>(gy*grid+gx);
            if ((occludedMask & (std::uint64_t{1} << bit)) != 0u) continue;
            const float u0=static_cast<float>(gx)/grid, u1=static_cast<float>(gx+1)/grid;
            const float v0=static_cast<float>(gy)/grid, v1=static_cast<float>(gy+1)/grid;
            const std::array<Vec3,4> quad{{pointAt(u0,v0),pointAt(u1,v0),
                                            pointAt(u1,v1),pointAt(u0,v1)}};
            AddFaceWithUv(out,quad,shade,TileForFace(def,face),u0,v0,u1,v1);
        }
    }
}

template <typename GetBlock>
void AppendBlockShape(std::vector<WorldVertex>& out, int x, int y, int z,
                      BlockId block, const BlockDefinition& def, GetBlock&& getBlock) {
    const float fx = static_cast<float>(x);
    const float fy = static_cast<float>(y);
    const float fz = static_cast<float>(z);

    // Keep shape-internal faces, cull full shared faces, and split partial coverage
    // where a neighbouring slab/stair/pane/fence only covers part of this face.
    const auto boxWithMask = [&](float x0, float y0, float z0,
                                 float x1, float y1, float z1, std::uint8_t mask) {
        AppendBoxWithNeighborOcclusion(out,x0,y0,z0,x1,y1,z1,def,block,x,y,z,mask,getBlock);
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

float VoxelWorld::Noise2D(float x,float z) const {
    const int ix=static_cast<int>(std::floor(x));
    const int iz=static_cast<int>(std::floor(z));
    const float fx=x-static_cast<float>(ix), fz=z-static_cast<float>(iz);
    // Gradient Perlin noise avoids the square-cell look of the original value
    // noise while remaining deterministic across chunks and Android ABIs.
    const auto gradient=[this](int px,int pz,float dx,float dz) {
        std::uint32_t h=seed_;
        h^=static_cast<std::uint32_t>(px)*0x9e3779b9u;
        h^=static_cast<std::uint32_t>(pz)*0x85ebca6bu;
        static constexpr std::array<std::array<float,2>,8> directions{{
            {{1.0f,0.0f}},{{-1.0f,0.0f}},{{0.0f,1.0f}},{{0.0f,-1.0f}},
            {{0.7071067f,0.7071067f}},{{-0.7071067f,0.7071067f}},
            {{0.7071067f,-0.7071067f}},{{-0.7071067f,-0.7071067f}}
        }};
        const auto& g=directions[Hash(h)&7u];
        return g[0]*dx+g[1]*dz;
    };
    const float u=fx*fx*fx*(fx*(fx*6.0f-15.0f)+10.0f);
    const float v=fz*fz*fz*(fz*(fz*6.0f-15.0f)+10.0f);
    const float n00=gradient(ix,iz,fx,fz);
    const float n10=gradient(ix+1,iz,fx-1.0f,fz);
    const float n01=gradient(ix,iz+1,fx,fz-1.0f);
    const float n11=gradient(ix+1,iz+1,fx-1.0f,fz-1.0f);
    return std::clamp(Lerp(Lerp(n00,n10,u),Lerp(n01,n11,u),v)*1.4142135f,-1.0f,1.0f);
}

float VoxelWorld::FractalNoise2D(float x,float z,int octaves,float persistence,float lacunarity) const {
    float amplitude=1.0f,frequency=1.0f,total=0.0f,normalizer=0.0f;
    const int count=std::clamp(octaves,1,6);
    for(int octave=0;octave<count;++octave) {
        total+=Noise2D(x*frequency,z*frequency)*amplitude;
        normalizer+=amplitude;
        amplitude*=std::clamp(persistence,0.2f,0.85f);
        frequency*=std::clamp(lacunarity,1.5f,3.0f);
    }
    return normalizer>0.0f?std::clamp(total/normalizer,-1.0f,1.0f):0.0f;
}

VoxelWorld::Biome VoxelWorld::GetBiome(int x,int z) const {
#ifndef MINEFADE_TEST_LEGACY_TERRAIN
    MfTerrainColumn rustSample{};
    if (minefade_terrain_sample_column(seed_, x, z, flatWorld_ ? 1u : 0u, &rustSample) != 0u &&
        rustSample.biome <= static_cast<std::uint8_t>(Biome::StonyPeaks)) {
        return static_cast<Biome>(rustSample.biome);
    }
#endif
    if (flatWorld_) return Biome::Plains;
    // Climate, erosion and continentalness are sampled at independent scales.
    // Broad fields define biome provinces; ridged and detail fields only modify
    // local shape so boundaries do not dissolve into noisy checkerboard patches.
    const float fx=static_cast<float>(x),fz=static_cast<float>(z);
    const float temperature=FractalNoise2D(fx*0.0028f+217.0f,fz*0.0028f-71.0f,3,0.52f,2.0f);
    const float humidity=FractalNoise2D(fx*0.0042f-493.0f,fz*0.0042f+119.0f,3,0.54f,2.0f);
    const float continental=FractalNoise2D(fx*0.0019f+901.0f,fz*0.0019f+401.0f,4,0.56f,2.0f);
    const float mountainField=FractalNoise2D(fx*0.009f-83.0f,fz*0.009f+29.0f,3,0.50f,2.1f);
    const float riverWarp=Noise2D(fx*0.0022f+173.0f,fz*0.0022f-311.0f)*0.75f;
    const float riverField=Noise2D(fx*0.0105f+riverWarp*2.0f+57.0f,
                                   fz*0.0105f-riverWarp*2.0f-93.0f);

    if(continental<-0.50f)return Biome::Ocean;
    if(continental>-0.30f&&continental<0.43f&&std::abs(riverField)<0.026f)
        return Biome::River;
    if(continental>-0.55f&&continental<-0.39f&&std::abs(riverField)>0.045f)
        return Biome::Beach;
    if(temperature<-0.52f&&mountainField>0.12f)return Biome::IceSpikes;
    if(temperature>0.38f&&humidity<-0.14f)return Biome::Badlands;
    if(temperature>0.27f&&humidity>0.42f&&continental<0.24f)return Biome::Jungle;
    if(temperature>0.16f&&humidity>0.47f&&continental<0.10f)return Biome::MangroveSwamp;
    if(humidity>0.48f&&temperature>-0.12f&&continental<0.24f)return Biome::Swamp;
    if(temperature<-0.15f&&humidity>0.08f)return Biome::Taiga;
    if(temperature>0.02f&&temperature<0.38f&&humidity>0.17f&&humidity<0.44f&&mountainField>0.02f)
        return Biome::CherryGrove;
    if(continental>0.38f&&mountainField>0.24f&&temperature>0.10f)return Biome::StonyPeaks;
    if(continental>0.38f&&mountainField>-0.10f)return Biome::Mountains;
    if(temperature>0.34f&&humidity<-0.04f)return Biome::Desert;
    if(temperature<-0.36f)return Biome::Snow;
    if(humidity>0.53f)return Biome::DarkForest;
    if(humidity>0.22f)return Biome::BirchForest;
    if(temperature>0.20f&&humidity<0.12f)return Biome::Savanna;
    if(humidity>0.08f)return Biome::Forest;
    if(temperature>-0.05f&&humidity<-0.20f&&continental>-0.18f)return Biome::MushroomFields;
    return Biome::Plains;
}

int VoxelWorld::TerrainHeight(int x,int z) const {
#ifndef MINEFADE_TEST_LEGACY_TERRAIN
    MfTerrainColumn rustSample{};
    if (minefade_terrain_sample_column(seed_, x, z, flatWorld_ ? 1u : 0u, &rustSample) != 0u) {
        return rustSample.height;
    }
#endif
    if (flatWorld_) return 3;
    const float fx=static_cast<float>(x),fz=static_cast<float>(z);
    const float continental=FractalNoise2D(fx*0.0019f+901.0f,fz*0.0019f+401.0f,4,0.56f,2.0f);
    const float erosion=FractalNoise2D(fx*0.0075f+31.0f,fz*0.0075f-17.0f,3,0.48f,2.1f);
    const float peakNoise=FractalNoise2D(fx*0.017f-83.0f,fz*0.017f+29.0f,3,0.56f,2.05f);
    const float detail=FractalNoise2D(fx*0.061f+151.0f,fz*0.061f-97.0f,2,0.36f,2.0f);
    const float ridged=1.0f-std::abs(peakNoise);
    const Biome biome=GetBiome(x,z);

    // Continental shelves, erosion, ridge noise and small octave detail form
    // broad coastlines, rolling hills, sharper mountain spines and local variation.
    const float continentalMask=std::clamp((continental+0.18f)*1.65f,0.0f,1.0f);
    const float mountainMask=std::clamp((continental-0.13f)*2.25f,0.0f,1.0f);
    float height=44.0f+continental*16.0f+erosion*8.5f
               +continentalMask*4.0f+mountainMask*(ridged*34.0f-5.0f)
               +detail*2.6f;

    if(biome==Biome::Desert||biome==Biome::Savanna||biome==Biome::Badlands)height+=1.5f;
    if(biome==Biome::Snow)height+=3.0f;
    if(biome==Biome::IceSpikes)height+=11.0f+std::max(0.0f,peakNoise)*13.0f;
    if(biome==Biome::StonyPeaks)height+=8.0f+ridged*7.0f;
    if(biome==Biome::Badlands)height=48.0f+continental*5.0f+std::abs(erosion)*4.0f+detail*1.3f;
    if(biome==Biome::MushroomFields)height=42.0f+erosion*2.2f+detail*1.1f;
    if(biome==Biome::Swamp||biome==Biome::MangroveSwamp)height=33.4f+erosion*1.9f+detail*0.7f;
    if(biome==Biome::Beach)height=29.0f+erosion*1.0f+detail*0.45f;
    if(biome==Biome::River)height=30.2f+erosion*1.1f+detail*0.45f;
    if(biome==Biome::Ocean)height=22.5f+continental*4.5f+erosion*1.8f;
    return std::clamp(static_cast<int>(std::lround(height)),5,kWorldHeight-7);
}


#ifdef MINEFADE_TEST_LEGACY_TERRAIN
VoxelWorld::LegacyTerrainSample VoxelWorld::LegacyTerrainSampleForTesting(int x, int z) const {
    LegacyTerrainSample sample{};
    sample.biome = static_cast<std::uint8_t>(GetBiome(x, z));
    sample.height = TerrainHeight(x, z);
    sample.temperature = FractalNoise2D(
        static_cast<float>(x) * 0.0028f + 217.0f,
        static_cast<float>(z) * 0.0028f - 71.0f, 3, 0.52f, 2.0f);
    sample.humidity = FractalNoise2D(
        static_cast<float>(x) * 0.0042f - 493.0f,
        static_cast<float>(z) * 0.0042f + 119.0f, 3, 0.54f, 2.0f);
    return sample;
}
#endif

VoxelWorld::Chunk VoxelWorld::MakeChunk(int chunkX,int chunkZ) const {
    Chunk chunk; chunk.x=chunkX;chunk.z=chunkZ;chunk.blocks.fill(BlockId::Air);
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
        return chunk;
    }

    // Rust prepares all 256 terrain columns and vertical noise fields in one batch.
    // A second Rust stage builds strata, caves, ores, surfaces and the water table;
    // C++ retains a fallback path and owns the remaining vegetation/structure stages.
    std::array<MfTerrainColumn, MINEFADE_TERRAIN_COLUMN_COUNT> terrainColumns{};
    // Reuse per-worker scratch storage: chunk generation is parallel, so each
    // worker owns its buffers without allocating ~450 KB for every chunk.
    thread_local std::array<MfTerrainNoiseColumn, MINEFADE_TERRAIN_COLUMN_COUNT> terrainNoiseScratch{};
    auto& terrainNoise = terrainNoiseScratch;
    const bool rustTerrainReady = minefade_terrain_generate_chunk(
        seed_, chunkX, chunkZ, 0u,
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

    thread_local std::array<std::uint16_t, kChunkVolume> rustBlocksScratch{};
    auto& rustBlocks = rustBlocksScratch;
    const bool rustBuildReady = rustTerrainReady && minefade_terrain_build_chunk(
        seed_, chunkX, chunkZ,
        terrainColumns.data(), static_cast<std::uint32_t>(terrainColumns.size()),
        terrainNoise.data(), static_cast<std::uint32_t>(terrainNoise.size()),
        customSurfaceBlocks.data(), customFillerBlocks.data(),
        static_cast<std::uint32_t>(customSurfaceBlocks.size()),
        rustBlocks.data(), static_cast<std::uint32_t>(rustBlocks.size())) != 0u;
    const bool rustVegetationReady = rustBuildReady && minefade_terrain_place_vegetation(
        seed_, chunkX, chunkZ, terrainColumns.data(),
        static_cast<std::uint32_t>(terrainColumns.size()), rustBlocks.data(),
        static_cast<std::uint32_t>(rustBlocks.size())) != 0u;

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
        const Biome biome = rustTerrainReady &&
            terrainColumn.biome <= static_cast<std::uint8_t>(Biome::StonyPeaks)
            ? static_cast<Biome>(terrainColumn.biome) : GetBiome(wx, wz);
        const int height = rustTerrainReady ? terrainColumn.height : TerrainHeight(wx, wz);
        const float climateTemperature = rustTerrainReady ? terrainColumn.temperature :
            FractalNoise2D(static_cast<float>(wx) * 0.0028f + 217.0f,
                           static_cast<float>(wz) * 0.0028f - 71.0f, 3, 0.52f, 2.0f);
        const float climateHumidity = rustTerrainReady ? terrainColumn.humidity :
            FractalNoise2D(static_cast<float>(wx) * 0.0042f - 493.0f,
                           static_cast<float>(wz) * 0.0042f + 119.0f, 3, 0.54f, 2.0f);
        const MfTerrainNoiseColumn& columnNoise = terrainNoise[columnIndex];
        const ModBiomeDefinition* customBiome = rustBuildReady ? nullptr :
            FindModBiomeForClimate(climateTemperature, climateHumidity);
        if (!rustBuildReady) {
        for(int y=0;y<=height;++y) {
            BlockId block = y < 17 ? BlockId::Deepslate : BlockId::Stone;
            if(y==height) {
                if(biome==Biome::Desert || biome==Biome::Ocean || biome==Biome::Beach) block=BlockId::Sand;
                else if(biome==Biome::River) block=BlockId::Gravel;
                else if(biome==Biome::Badlands) block=BlockId::HardenedClay;
                else if(biome==Biome::MushroomFields) block=BlockId::Mycelium;
                else if(biome==Biome::MangroveSwamp) block=BlockId::Mud;
                else if(biome==Biome::IceSpikes) block=BlockId::PackedIce;
                else if(biome==Biome::Snow || (biome==Biome::Mountains && height>69)) block=BlockId::Snow;
                else if(biome==Biome::StonyPeaks && height>63) block=BlockId::Stone;
                else block=BlockId::Grass;
            } else if(y>=height-3) {
                block=(biome==Biome::Desert || biome==Biome::Savanna || biome==Biome::Beach)?BlockId::Sand:
                      biome==Biome::Badlands?BlockId::RedSandstone:
                      biome==Biome::MangroveSwamp?BlockId::Mud:BlockId::Dirt;
            } else {
                // Two differently scaled cave fields make winding chambers and
                // connecting passages. The vertical term opens larger caverns
                // deeper underground while preserving a solid surface roof.
                const float fy = static_cast<float>(y);
                const float caveA = rustTerrainReady ? columnNoise.cave_a[y] :
                    Noise2D(static_cast<float>(wx)*0.086f+fy*0.029f,
                            static_cast<float>(wz)*0.086f-fy*0.033f);
                const float caveB = rustTerrainReady ? columnNoise.cave_b[y] :
                    Noise2D(static_cast<float>(wx)*0.047f-fy*0.018f+45.0f,
                            static_cast<float>(wz)*0.047f+fy*0.023f-12.0f);
                const float caveGate=0.70f+fy*0.0007f;
                const float cavern = rustTerrainReady ? columnNoise.cavern[y] :
                    Noise2D(static_cast<float>(wx)*0.031f+fy*0.014f+81.0f,
                            static_cast<float>(wz)*0.031f-fy*0.016f-46.0f);
                const bool broadCavern=y>14&&y<height-10&&cavern>0.73f&&caveB>0.05f;
                const bool windingTunnel=y>8&&y<height-6&&caveA>caveGate&&caveB>0.16f;
                if(broadCavern||windingTunnel) {
                    block=BlockId::Air;
                    const float caveClimate = rustTerrainReady ? columnNoise.cave_climate :
                        Noise2D(static_cast<float>(wx)*0.013f+49.0f,
                                static_cast<float>(wz)*0.013f-83.0f);
                    if(y<38 && biome==Biome::Jungle && caveClimate>0.68f && (Hash(seed_^static_cast<std::uint32_t>(wx*31+wz*17+y*7))%17u)==0u)
                        block=BlockId::MossyCobblestone;
                    else if(y<30 && caveClimate>0.77f && cavern>0.62f && (Hash(seed_^static_cast<std::uint32_t>(wx*13+wz*29+y*11))%29u)==0u)
                        block=BlockId::Calcite;
                    else if(y<14 && caveClimate<-0.70f && cavern>0.60f && (Hash(seed_^static_cast<std::uint32_t>(wx*19+wz*23+y*5))%31u)==0u)
                        block=BlockId::Sculk;
                } else {
                    const float ore = rustTerrainReady ? columnNoise.ore[y] :
                        Noise2D(static_cast<float>(wx)*0.29f+fy*0.13f,
                                static_cast<float>(wz)*0.29f-fy*0.17f);
                    if (y < 17) {
                        // The deep layer is visually and mechanically distinct.
                        if(ore>0.91f) block=BlockId::DeepslateDiamondOre;
                        else if(ore<-0.90f) block=BlockId::DeepslateGoldOre;
                        else if(ore>0.82f) block=BlockId::DeepslateIronOre;
                        else if(ore<-0.78f) block=BlockId::DeepslateCoalOre;
                        else if(y<14 && ore>0.76f && caveB<-0.4f) block=BlockId::DeepslateRedstoneOre;
                        else if(ore<-0.83f && caveB>0.55f) block=BlockId::DeepslateLapisOre;
                        else if(ore>0.75f && caveB>0.55f) block=BlockId::DeepslateEmeraldOre;
                        else if(ore>-0.74f && ore<-0.70f && caveB<-0.25f) block=BlockId::DeepslateCopperOre;
                    } else {
                        if(y<18 && ore>0.91f)block=BlockId::DiamondOre;
                        else if(y<27 && ore<-0.90f)block=BlockId::GoldOre;
                        else if(y<42 && ore>0.82f)block=BlockId::IronOre;
                        else if(y<55 && ore<-0.78f)block=BlockId::CoalOre;
                        else if(y<31 && ore>0.76f && caveB<-0.4f)block=BlockId::RedstoneOre;
                        else if(y<39 && ore<-0.83f && caveB>0.55f)block=BlockId::LapisOre;
                        else if(y<58 && ore>0.69f && ore<0.73f)block=BlockId::CopperOre;
                    }
                }
            }
            if (customBiome != nullptr && (y == height || y >= height - 3)) {
                const std::string& customKey = y == height
                    ? customBiome->surfaceBlock : customBiome->fillerBlock;
                if (!customKey.empty()) {
                    const BlockId customBlock = ResolveModBlockId(customKey);
                    const BlockDefinition* customDefinition = GetBlockDefinition(customBlock);
                    if (customBlock != BlockId::Air && customDefinition != nullptr &&
                        customDefinition->shape == BlockShape::Cube &&
                        (customDefinition->flags & BlockOpaque) != 0u) {
                        block = customBlock;
                    }
                }
            }
            chunk.blocks[Index(x,y,z)]=block;
        }
        // Oceans and low-lying wetlands fill to the common water table.
        if(height<kSeaLevel && (biome==Biome::Ocean || biome==Biome::Swamp || biome==Biome::MangroveSwamp || biome==Biome::River || biome==Biome::Beach)) {
            for(int y=height+1;y<=kSeaLevel;++y)chunk.blocks[Index(x,y,z)]=BlockId::Water;
        }
        }
        if (!rustVegetationReady) {
        const std::uint32_t cellHash=Hash(seed_^static_cast<std::uint32_t>((wx/7)*0x45d9f3bu)^static_cast<std::uint32_t>((wz/7)*0x119de1f3u));
        const bool treeCell=(cellHash%9u)==0u&&(x%7==3)&&(z%7==3);
        const bool forestBiome=biome==Biome::Forest||biome==Biome::Plains||biome==Biome::Swamp||
            biome==Biome::Taiga||biome==Biome::BirchForest||biome==Biome::DarkForest||
            biome==Biome::Jungle||biome==Biome::CherryGrove||biome==Biome::MangroveSwamp;
        const int trunkHeight=(biome==Biome::Jungle?7:4)+static_cast<int>((cellHash>>9u)%3u);
        if(treeCell&&forestBiome&&height+trunkHeight+2<kWorldHeight) {
            const bool cherry=biome==Biome::CherryGrove;
            const bool mangrove=biome==Biome::MangroveSwamp;
            const BlockId trunk=cherry?BlockId::CherryLog:(mangrove?BlockId::MangroveLog:BlockId::Log);
            const BlockId leaves=cherry?BlockId::CherryLeaves:(mangrove?BlockId::MangroveLeaves:
                ((biome==Biome::Taiga||biome==Biome::DarkForest)?BlockId::Leaves2:BlockId::Leaves));
            for(int dy=1;dy<=trunkHeight;++dy)chunk.blocks[Index(x,height+dy,z)]=trunk;
            const int crownRadius=biome==Biome::Jungle?3:2;
            for(int dy=trunkHeight-1;dy<=trunkHeight+2;++dy)
                for(int dz=-crownRadius;dz<=crownRadius;++dz)for(int dx=-crownRadius;dx<=crownRadius;++dx) {
                    const int radius=std::abs(dx)+std::abs(dz)+(dy==trunkHeight+2?1:0);
                    if(radius>crownRadius*2)continue;
                    const int lx=x+dx,lz=z+dz;
                    if(lx>=0&&lx<kChunkSize&&lz>=0&&lz<kChunkSize&&
                       chunk.blocks[Index(lx,height+dy,lz)]==BlockId::Air)
                        chunk.blocks[Index(lx,height+dy,lz)]=leaves;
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
            for(int dy=1;dy<=cactusHeight;++dy)chunk.blocks[Index(x,height+dy,z)]=BlockId::Cactus;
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

    return chunk;
}

const VoxelWorld::Chunk* VoxelWorld::FindChunk(int chunkX,int chunkZ) const {
    const auto it=chunks_.find({chunkX,chunkZ});return it==chunks_.end()?nullptr:&it->second;
}
VoxelWorld::Chunk* VoxelWorld::FindChunk(int chunkX,int chunkZ) {
    const auto it=chunks_.find({chunkX,chunkZ});return it==chunks_.end()?nullptr:&it->second;
}

void VoxelWorld::InvalidateChunkMesh(int chunkX, int chunkZ) {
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
                return MakeChunk(chunkX, chunkZ);
            });
            pendingChunkJobs_.push_back(std::move(job));
        } catch (const std::system_error&) {
            asyncGenerationDisabled_ = true;
            generationQueue_.push_front(key);
            break;
        }
    }
}

void VoxelWorld::RequestGenerateAround(int worldX, int worldZ, int radiusInChunks) {
    const int centerX = FloorDiv(worldX, kChunkSize);
    const int centerZ = FloorDiv(worldZ, kChunkSize);
    radiusInChunks = std::clamp(radiusInChunks, 0, 8);
    if (generationRequestEpoch_ == std::numeric_limits<std::uint64_t>::max())
        generationRequestEpoch_ = 1u;
    else
        ++generationRequestEpoch_;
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
    std::sort(missing.begin(), missing.end(), [centerX, centerZ](const auto& a, const auto& b) {
        const int da = (a.first - centerX) * (a.first - centerX) + (a.second - centerZ) * (a.second - centerZ);
        const int db = (b.first - centerX) * (b.first - centerX) + (b.second - centerZ) * (b.second - centerZ);
        return da == db ? (a.second == b.second ? a.first < b.first : a.second < b.second) : da < db;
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
                    if (chunks_.find(key) == chunks_.end()) {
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
            Chunk chunk = MakeChunk(key.first, key.second);
            chunks_.emplace(key, std::move(chunk));
            InvalidateChunkAndNeighbors(key.first, key.second);
            addedChunk = true;
        }
    }
    return addedChunk;
}

void VoxelWorld::WaitForChunkGeneration() {
    while (!pendingChunkJobs_.empty() || !generationQueue_.empty()) {
        StartNextChunkJob();
        if (asyncGenerationDisabled_ && !generationQueue_.empty()) {
            const auto key = generationQueue_.front();
            generationQueue_.pop_front();
            queuedChunks_.erase(key);
            if (chunks_.find(key) == chunks_.end()) {
                Chunk chunk = MakeChunk(key.first, key.second);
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
                    if (chunks_.find(job.key) == chunks_.end()) {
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
    DiscardPendingMeshBuild();
    WaitForChunkGeneration();
    generationQueue_.clear();
    queuedChunks_.clear();
    const int centerX=FloorDiv(worldX,kChunkSize),centerZ=FloorDiv(worldZ,kChunkSize);
    radiusInChunks=std::clamp(radiusInChunks,0,8);
    for(int z=centerZ-radiusInChunks;z<=centerZ+radiusInChunks;++z)
        for(int x=centerX-radiusInChunks;x<=centerX+radiusInChunks;++x)
            if(chunks_.find({x,z})==chunks_.end()) {
                chunks_.emplace(std::make_pair(x,z),MakeChunk(x,z));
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
    if(y<0||y>=kWorldHeight||!IsValidBlock(block))return false;
    Chunk* chunk=FindChunk(FloorDiv(x,kChunkSize),FloorDiv(z,kChunkSize));if(chunk==nullptr)return false;
    const int localX = PositiveMod(x, kChunkSize);
    const int localZ = PositiveMod(z, kChunkSize);
    BlockId& stored = chunk->blocks[Index(localX, y, localZ)];
    if (stored == block) return true;
    stored = block;
    InvalidateChunkMesh(chunk->x, chunk->z);
    if (localX == 0) InvalidateChunkMesh(chunk->x - 1, chunk->z);
    if (localX == kChunkSize - 1) InvalidateChunkMesh(chunk->x + 1, chunk->z);
    if (localZ == 0) InvalidateChunkMesh(chunk->x, chunk->z - 1);
    if (localZ == kChunkSize - 1) InvalidateChunkMesh(chunk->x, chunk->z + 1);
    return true;
}
bool VoxelWorld::IsSolid(int x,int y,int z) const {
    const BlockId block=GetBlock(x,y,z);return HasBlockFlag(block,BlockCollidable);
}
bool VoxelWorld::IsOpaque(int x,int y,int z) const {
    const BlockId block=GetBlock(x,y,z);return HasBlockFlag(block,BlockOpaque);
}
int VoxelWorld::GetSurfaceHeight(int x,int z) const {
    for(int y=kWorldHeight-1;y>=0;--y)if(IsSolid(x,y,z))return y;
    return 0;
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
                const Chunk* current = FindChunk(completed.key.first, completed.key.second);
                if (current != nullptr && current->revision == completed.sourceRevision) {
                    chunkMeshCache_[completed.key] = std::move(completed.mesh);
                    dirtyChunkMeshes_.erase(completed.key);
                } else if (current != nullptr) {
                    // A block edit or newly generated neighbour changed the
                    // source revision while the worker was running.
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
                    const std::uint32_t snapshotSeed = seed_;
                    try {
                        pendingMeshBuild_ = std::async(std::launch::async,
                            [snapshotSeed, targetKey, sourceRevision, centerWorldX, centerWorldZ,
                             radiusInChunks, targetLod, lodEnabled,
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
                                    targetKey, sourceRevision, std::move(built->second)};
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
        std::array<std::uint16_t, 18u * kWorldHeight * 18u> rustHalo{};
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
    for (const auto& entry : chunks_) {
        for (BlockId block : entry.second.blocks) {
            const BlockDefinition* definition = GetBlockDefinition(block);
            if (definition == nullptr || definition->key == nullptr) continue;
            const std::string_view key(definition->key);
            if (key.find(':') == std::string_view::npos) continue;
            used.emplace(static_cast<std::uint16_t>(definition->id), std::string(key));
        }
    }
    std::vector<UsedModBlockId> result;
    result.reserve(used.size());
    for (const auto& entry : used) result.push_back({entry.first, entry.second});
    return result;
}

bool VoxelWorld::Save(const std::string& filePath,const Vec3& playerPosition,
                      const std::array<std::uint32_t,36>& inventory) const {
    if(chunks_.size()>kMaxSavedChunks||!std::isfinite(playerPosition.x)||!std::isfinite(playerPosition.y)||!std::isfinite(playerPosition.z))return false;
    try {
        const std::filesystem::path path(filePath);if(path.has_parent_path())std::filesystem::create_directories(path.parent_path());
        const std::filesystem::path temp=path.string()+".tmp";
        std::ofstream file(temp,std::ios::binary|std::ios::trunc);if(!file)return false;
        constexpr char magic[8]={'M','F','V','O','X','0','0','4'};
        const std::uint32_t count=static_cast<std::uint32_t>(chunks_.size());
        file.write(magic,sizeof(magic));file.write(reinterpret_cast<const char*>(&seed_),sizeof(seed_));
        file.write(reinterpret_cast<const char*>(&generationVersion_),sizeof(generationVersion_));
        file.write(reinterpret_cast<const char*>(&playerPosition),sizeof(playerPosition));
        file.write(reinterpret_cast<const char*>(inventory.data()),static_cast<std::streamsize>(inventory.size()*sizeof(inventory[0])));
        file.write(reinterpret_cast<const char*>(&count),sizeof(count));
        for(const auto& pair:chunks_) {
            const Chunk& chunk=pair.second;
            file.write(reinterpret_cast<const char*>(&chunk.x),sizeof(chunk.x));file.write(reinterpret_cast<const char*>(&chunk.z),sizeof(chunk.z));
            file.write(reinterpret_cast<const char*>(chunk.blocks.data()),static_cast<std::streamsize>(chunk.blocks.size()*sizeof(BlockId)));
        }
        file.flush();if(!file){file.close();std::filesystem::remove(temp);return false;}file.close();
        std::error_code ec;
        std::filesystem::rename(temp,path,ec);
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
        return true;
    } catch(...) { return false; }
}

bool VoxelWorld::Load(const std::string& filePath,Vec3& playerPosition,
                      std::array<std::uint32_t,36>& inventory) {
    DiscardPendingMeshBuild();
    WaitForChunkGeneration();
    generationQueue_.clear();
    queuedChunks_.clear();
    std::ifstream file(filePath,std::ios::binary);if(!file)return false;
    char magic[8]{};file.read(magic,sizeof(magic));if(!file)return false;
    const bool legacy=std::memcmp(magic,"MFVOX001",8)==0;
    const bool version2=std::memcmp(magic,"MFVOX002",8)==0;
    const bool version3=std::memcmp(magic,"MFVOX003",8)==0;
    const bool version4=std::memcmp(magic,"MFVOX004",8)==0;
    if(!legacy&&!version2&&!version3&&!version4)return false;
    std::uint32_t loadedSeed=0,loadedGenerationVersion=kCurrentGenerationVersion,count=0;Vec3 loadedPlayer{};std::array<std::uint32_t,36> loadedInventory{};
    file.read(reinterpret_cast<char*>(&loadedSeed),sizeof(loadedSeed));
    if(version4)file.read(reinterpret_cast<char*>(&loadedGenerationVersion),sizeof(loadedGenerationVersion));
    file.read(reinterpret_cast<char*>(&loadedPlayer),sizeof(loadedPlayer));
    if(legacy) {
        std::array<std::uint16_t,9> old{};file.read(reinterpret_cast<char*>(old.data()),static_cast<std::streamsize>(sizeof(old)));
        for(std::size_t i=0;i<old.size();++i){const std::uint16_t oldId=old[i]/1000u,amount=old[i]%1000u;loadedInventory[i]=static_cast<std::uint32_t>(RemapLegacyInventoryId(oldId))*1000u+amount;}
    } else if(version2) {
        std::array<std::uint32_t,9> old{};file.read(reinterpret_cast<char*>(old.data()),static_cast<std::streamsize>(sizeof(old)));
        std::copy(old.begin(),old.end(),loadedInventory.begin());
    } else {
        file.read(reinterpret_cast<char*>(loadedInventory.data()),static_cast<std::streamsize>(sizeof(loadedInventory)));
    }
    file.read(reinterpret_cast<char*>(&count),sizeof(count));
    if(!file||count>kMaxSavedChunks||loadedGenerationVersion==0u||loadedGenerationVersion>kCurrentGenerationVersion||!std::isfinite(loadedPlayer.x)||!std::isfinite(loadedPlayer.y)||!std::isfinite(loadedPlayer.z))return false;
    std::map<std::pair<int,int>,Chunk> loadedChunks;
    for(std::uint32_t i=0;i<count;++i) {
        Chunk chunk;file.read(reinterpret_cast<char*>(&chunk.x),sizeof(chunk.x));file.read(reinterpret_cast<char*>(&chunk.z),sizeof(chunk.z));if(!file)return false;
        if(legacy) {
            std::array<std::uint8_t,kChunkVolume> oldBlocks{};file.read(reinterpret_cast<char*>(oldBlocks.data()),static_cast<std::streamsize>(oldBlocks.size()));if(!file)return false;
            for(std::size_t n=0;n<oldBlocks.size();++n)chunk.blocks[n]=static_cast<BlockId>(RemapLegacyBlock(oldBlocks[n]));
        } else {
            file.read(reinterpret_cast<char*>(chunk.blocks.data()),static_cast<std::streamsize>(chunk.blocks.size()*sizeof(BlockId)));if(!file)return false;
            for (BlockId& block : chunk.blocks) {
                const auto rawId = static_cast<std::uint16_t>(block);
                if (!IsValidBlock(block) && rawId < static_cast<std::uint16_t>(BlockId::Count))
                    block = BlockId::Air;
            }
        }
        if(!loadedChunks.emplace(std::make_pair(chunk.x,chunk.z),std::move(chunk)).second)return false;
    }
    if(file.peek()!=std::char_traits<char>::eof())return false;
    for (std::uint32_t& encoded : loadedInventory) {
        if (encoded == 0u) continue;
        const std::uint32_t itemId = encoded / 1000u;
        const std::uint32_t quantity = encoded % 1000u;
        const BlockDefinition* definition =
            GetBlockDefinition(static_cast<BlockId>(itemId));
        if (itemId == 0u || quantity == 0u || quantity > 99u ||
            (definition == nullptr && itemId < static_cast<std::uint32_t>(BlockId::Count)) ||
            (definition != nullptr && definition->stackLimit > 0u && quantity > definition->stackLimit)) {
            encoded = 0u;
        }
    }
    seed_=loadedSeed;generationVersion_=loadedGenerationVersion;chunks_=std::move(loadedChunks);chunkMeshCache_.clear();dirtyChunkMeshes_.clear();playerPosition=loadedPlayer;inventory=loadedInventory;return true;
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
