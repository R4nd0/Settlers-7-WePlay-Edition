// Denser rock meshes (docs/REMASTER-MATERIALS.md, "Rock geometry"). No Direct3D, no host:
// on12_spatial_hook_geometry_test.cpp runs it alone.
//
// Input is a mesh as the game keeps it for its cliff programs: vertices of 24 bytes, 16-bit
// indices, up to eight equal copies that differ in position.w only. Every triangle becomes
// split * split smaller ones, in the same order, so a range of the original draw is the same
// range times split * split. Points on a shared edge come from that edge alone: no cracks.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

namespace RemasterGeometry {
struct Vertex { std::uint16_t position[4], uv[2]; std::uint8_t normal[4], tangent[4], rest[4]; };
static_assert(sizeof(Vertex) == 24, "vertex layout of the cliff programs");
constexpr unsigned MostCopies = 8, MostVertices = 4096, MostTriangles = 4096, MostSplit = 8;

struct Vec {
    float x = 0, y = 0, z = 0;
    Vec operator+(Vec o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec operator-(Vec o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec operator*(float s) const { return {x * s, y * s, z * s}; }
};
inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float Length(Vec a) { return std::sqrt(Dot(a, a)); }
inline Vec Unit(Vec a, Vec otherwise = {0, 0, 1}) { const float n = Length(a); return n > 1e-6f ? a * (1 / n) : otherwise; }

inline float FromHalf(std::uint16_t h) {
    const std::uint32_t sign = (h & 0x8000u) << 16, e = (h >> 10) & 31, m = h & 1023;
    if (!e) return (sign ? -1.f : 1.f) * m * 5.9604645e-8f;
    const std::uint32_t bits = sign | (e == 31 ? 0x7f800000u : (e + 112) << 23) | m << 13; float f; std::memcpy(&f, &bits, 4); return f;
}
inline std::uint16_t ToHalf(float f) {  // to nearest; what is too small becomes 0
    std::uint32_t b; std::memcpy(&b, &f, 4);
    const std::uint32_t sign = (b >> 16) & 0x8000u; b &= 0x7fffffffu;
    if (b >= 0x477ff000u) return static_cast<std::uint16_t>(sign | 0x7bffu);
    if (b < 0x38800000u) { const std::uint32_t m = static_cast<std::uint32_t>(std::fabs(f) * 16777216.f + .5f); return static_cast<std::uint16_t>(m ? sign | m : 0); }
    return static_cast<std::uint16_t>(sign | ((b - 0x38000000u + 0x1000u) >> 13));
}
inline std::uint8_t ToByte(float f) { return static_cast<std::uint8_t>(std::clamp(f * 127.5f + 128.f, 0.f, 255.f)); }
inline Vec Direction(const std::uint8_t* b) { return {b[0] / 127.5f - 1, b[1] / 127.5f - 1, b[2] / 127.5f - 1}; }

struct Settings {
    float round = .85f;     // 0 flat triangles, 1 the full curve through the game's normals
    float bulge = 70;       // the curve leaves the flat triangle by less than this (cm)
    float depth = 42;       // clefts between the blocks (cm)
    float swell = 26;       // slow waves of the surface (cm, both ways)
    float block = 520;      // size of a block (cm)
    float shade = .9f;      // how much of the new slopes the light sees
    float lean = .93f;      // cosine of the most a normal may lean from the surface as it now is
    float full = 1500;      // a rock of this height or more gets all of it, a smaller one its share (cm)
};

// One copy of the game's mesh, checked and welded.
struct Source {
    std::vector<Vertex> vertices; std::vector<std::uint16_t> indices; unsigned copies = 0; float edge = 0, size = 0;  // mean edge, smallest extent
    std::vector<unsigned> point;  // vertex -> place
    std::vector<Vec> place, normal; std::vector<char> fixed;  // place: stays where it is
    std::map<std::pair<unsigned, unsigned>, bool> flat;  // edge of two places: no curve
    unsigned Triangles() const { return static_cast<unsigned>(indices.size() / 3); }
};

// False: not such a mesh, the original stays.
inline bool Read(const Vertex* vertices, size_t vertex_count, const std::uint16_t* indices, size_t index_count, Source& out) {
    out = {};
    const std::uint16_t one = ToHalf(1);
    size_t count = 0, used = 0;
    while (count < vertex_count && !vertices[count].position[3]) ++count;
    if (count == vertex_count || vertices[count].position[3] != one) return false;  // no second copy: not a mesh of the cliff programs
    while (used < index_count && indices[used] < count) ++used;
    if (count < 3 || count > MostVertices || used < 3 || used % 3 || used / 3 > MostTriangles) return false;
    for (out.copies = 1; out.copies < MostCopies; ++out.copies) {
        const size_t k = out.copies, v = k * count, i = k * used; bool same = v + count <= vertex_count && i + used <= index_count;
        const std::uint16_t w = ToHalf(static_cast<float>(k));
        for (size_t n = 0; same && n < count; ++n) { Vertex a = vertices[v + n]; same = a.position[3] == w; a.position[3] = 0; same = same && !std::memcmp(&a, vertices + n, sizeof a); }
        for (size_t n = 0; same && n < used; ++n) same = indices[i + n] == indices[n] + v;
        if (!same) break;
    }
    out.vertices.assign(vertices, vertices + count); out.indices.assign(indices, indices + used);
    std::map<std::array<float, 3>, unsigned> places; std::vector<Vec> sum;
    for (const auto& v : out.vertices) {
        const std::array<float, 3> p{FromHalf(v.position[0]) + 0.f, FromHalf(v.position[1]) + 0.f, FromHalf(v.position[2]) + 0.f};
        for (const float f : p) if (!std::isfinite(f)) return false;
        const auto at = places.try_emplace(p, static_cast<unsigned>(places.size()));
        if (at.second) { out.place.push_back({p[0], p[1], p[2]}); sum.push_back({}); }
        out.point.push_back(at.first->second); sum[at.first->second] = sum[at.first->second] + Unit(Direction(v.normal));
    }
    out.fixed.assign(sum.size(), 0);
    for (size_t n = 0; n < sum.size(); ++n) { out.fixed[n] = Length(sum[n]) < .3f; out.normal.push_back(Unit(sum[n])); }
    std::map<std::pair<unsigned, unsigned>, std::pair<int, int>> edges; double length = 0;
    for (size_t n = 0; n < used; ++n) {
        const unsigned a = out.point[out.indices[n]], b = out.point[out.indices[n % 3 == 2 ? n - 2 : n + 1]];
        auto& e = edges[{(std::min)(a, b), (std::max)(a, b)}]; ++(a < b ? e.first : e.second);
        length += Length(out.place[a] - out.place[b]);
    }
    out.edge = static_cast<float>(length / used);
    Vec low = out.place[0], high = low;
    for (const Vec p : out.place) { low = {(std::min)(low.x, p.x), (std::min)(low.y, p.y), (std::min)(low.z, p.z)}; high = {(std::max)(high.x, p.x), (std::max)(high.y, p.y), (std::max)(high.z, p.z)}; }
    out.size = (std::min)({high.x - low.x, high.y - low.y, high.z - low.z});
    // An edge without exactly two sides may touch something else: it keeps its line.
    for (const auto& e : edges) if (e.second != std::pair<int, int>{1, 1}) { out.flat[e.first] = true; out.fixed[e.first.first] = out.fixed[e.first.second] = 1; }
    return true;
}

namespace Detail {
inline std::uint32_t Mix(int x, int y, int z) { std::uint32_t h = static_cast<std::uint32_t>(x) * 73856093u ^ static_cast<std::uint32_t>(y) * 19349663u ^ static_cast<std::uint32_t>(z) * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; return h ^ h >> 15; }
inline float Smooth(float t) { return t * t * (3 - 2 * t); }
inline float Value(Vec p) {  // -1 to 1
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z), x = Smooth(p.x - fx), y = Smooth(p.y - fy), z = Smooth(p.z - fz);
    const int ix = static_cast<int>(fx), iy = static_cast<int>(fy), iz = static_cast<int>(fz); float sum = 0;
    for (int n = 0; n < 8; ++n) sum += ((Mix(ix + (n & 1), iy + (n >> 1 & 1), iz + (n >> 2)) & 0xffff) / 32767.5f - 1) * (n & 1 ? x : 1 - x) * (n >> 1 & 1 ? y : 1 - y) * (n >> 2 ? z : 1 - z);
    return sum;
}
// Distance to the border between two blocks: 0 in the cleft.
inline float Border(Vec p) {
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z); float near1 = 9, near2 = 9;
    for (int z = -1; z < 2; ++z) for (int y = -1; y < 2; ++y) for (int x = -1; x < 2; ++x) {
        const std::uint32_t h = Mix(static_cast<int>(fx) + x, static_cast<int>(fy) + y, static_cast<int>(fz) + z);
        const float dx = fx + x + .15f + .7f * (h & 1023) / 1023.f - p.x, dy = fy + y + .15f + .7f * (h >> 10 & 1023) / 1023.f - p.y, dz = fz + z + .15f + .7f * (h >> 20 & 1023) / 1023.f - p.z;
        const float d = dx * dx + dy * dy + dz * dz;
        if (d < near1) { near2 = near1; near1 = d; } else if (d < near2) near2 = d;
    }
    return std::sqrt(near2) - std::sqrt(near1);
}
}
// Height of the surface over the curve, as a share of the rock, at a point of the mesh in the same share.
inline float Height(Vec p, const Settings& s) {
    const float size = 1 / s.block;
    const Vec bent{p.x + 90 * Detail::Value(p * .0041f), p.y + 90 * Detail::Value(p * .0041f + Vec{31, 7, 0}), p.z};
    const float border = Detail::Border({bent.x * size, bent.y * size, bent.z * size * 1.3f}), cleft = (std::max)(0.f, 1 - border * 2.6f);
    return -s.depth * cleft * cleft + s.swell * (Detail::Value(p * .0048f) * .7f + Detail::Value(p * .0113f + Vec{5, 9, 2}) * .3f);
}

struct Mesh {
    std::vector<Vertex> vertices; std::vector<std::uint32_t> indices;  // all copies
    unsigned copies = 0, split = 0, copy_vertices = 0, source_vertices = 0, source_indices = 0;
    size_t Bytes() const { return vertices.size() * sizeof(Vertex) + indices.size() * (vertices.size() > 65535 ? 4 : 2); }
};

inline unsigned Split(float edge, float wanted) { return static_cast<unsigned>(std::clamp(edge / wanted + .5f, 1.f, static_cast<float>(MostSplit))); }
// Bytes the result will have at most, before the work is done.
inline size_t Estimate(const Source& s, unsigned split) { const size_t t = s.Triangles(), v = s.vertices.size() + t * 3 * (split - 1) / 2 + t * split + t * (split - 1) * (split - 2) / 2; return s.copies * (v * sizeof(Vertex) + t * split * split * 6); }

// The programs of the game choose the side from which they project a texture by the normal. Where
// that leans far from the surface, the texture is drawn out into streaks. The game's meshes keep
// the two together; the curve and the height above do not everywhere, so the normals follow here.
inline void Follow(Mesh& m, float lean) {
    std::map<std::array<std::uint16_t, 3>, unsigned> places; std::vector<unsigned> point; std::vector<Vec> sum;
    const auto at = [](const Vertex& v) { return Vec{FromHalf(v.position[0]), FromHalf(v.position[1]), FromHalf(v.position[2])}; };
    for (const Vertex& v : m.vertices) { point.push_back(places.try_emplace({v.position[0], v.position[1], v.position[2]}, static_cast<unsigned>(places.size())).first->second); if (places.size() > sum.size()) sum.push_back({}); }
    float outward = 0;
    for (size_t n = 0; n < m.indices.size(); n += 3) {
        const Vertex &a = m.vertices[m.indices[n]], &b = m.vertices[m.indices[n + 1]], &c = m.vertices[m.indices[n + 2]];
        const Vec p = at(b) - at(a), q = at(c) - at(a), g{p.y * q.z - p.z * q.y, p.z * q.x - p.x * q.z, p.x * q.y - p.y * q.x};
        outward += Dot(g, Direction(a.normal) + Direction(b.normal) + Direction(c.normal));
        for (int k = 0; k < 3; ++k) { Vec& s = sum[point[m.indices[n + k]]]; s = s + g; }
    }
    const float side = std::sqrt((std::max)(0.f, 1 - lean * lean));
    for (size_t n = 0; n < m.vertices.size(); ++n) {
        Vertex& v = m.vertices[n]; const Vec old = Unit(Direction(v.normal)), g = Unit(sum[point[n]] * (outward < 0 ? -1.f : 1.f), old); const float d = Dot(old, g);
        if (d >= lean) continue;
        const Vec now = Unit(g * lean + Unit(old - g * d, {0, 0, 0}) * side, g); Vec t = Direction(v.tangent); t = Unit(t - now * Dot(t, now), Direction(v.tangent));
        v.normal[0] = ToByte(now.x); v.normal[1] = ToByte(now.y); v.normal[2] = ToByte(now.z); v.tangent[0] = ToByte(t.x); v.tangent[1] = ToByte(t.y); v.tangent[2] = ToByte(t.z);
    }
}

inline bool Refine(const Source& in, unsigned split, const Settings& s, Mesh& out) {
    if (split < 2 || split > MostSplit || !in.copies) return false;
    out = {}; out.copies = in.copies; out.split = split; out.source_vertices = static_cast<unsigned>(in.vertices.size()); out.source_indices = static_cast<unsigned>(in.indices.size());
    const float step = 1.f / split, scale = std::clamp(in.size / s.full, .02f, 1.f), bulge = s.bulge * scale;
    const auto curve = [&](Vec flat, Vec round) { const Vec d = (round - flat) * s.round; const float n = Length(d); return flat + d * (bulge / (bulge + n + 1e-6f)); };
    const auto control = [&](unsigned a, unsigned b) { const Vec p = in.place[a], q = in.place[b], n = in.normal[a]; return (p * 2 + q - n * Dot(q - p, n)) * (1 / 3.f); };
    // The place on the curve, a normal, the share of the height (0 at fixed places), and the attributes.
    const auto emit = [&](Vec p, Vec n, float share, Vertex v) {
        n = Unit(n);
        if (share > 0) {
            const Vec at = p * (1 / scale); const float h = Height(at, s), e = 12; const Vec slope{(Height(at + Vec{e, 0, 0}, s) - h) / e, (Height(at + Vec{0, e, 0}, s) - h) / e, (Height(at + Vec{0, 0, e}, s) - h) / e};
            p = p + n * (h * scale * share); n = Unit(n - (slope - n * Dot(slope, n)) * (s.shade * share), n);
        }
        Vec t = Direction(v.tangent); t = Unit(t - n * Dot(t, n), {1, 0, 0});
        v.position[0] = ToHalf(p.x); v.position[1] = ToHalf(p.y); v.position[2] = ToHalf(p.z);
        v.normal[0] = ToByte(n.x); v.normal[1] = ToByte(n.y); v.normal[2] = ToByte(n.z);
        v.tangent[0] = ToByte(t.x); v.tangent[1] = ToByte(t.y); v.tangent[2] = ToByte(t.z);
        out.vertices.push_back(v); return static_cast<std::uint32_t>(out.vertices.size() - 1);
    };
    const auto blend = [&](const Vertex& a, const Vertex& b, const Vertex& c, float u, float v, float w) {
        Vertex r = u >= v && u >= w ? a : v >= w ? b : c;
        for (int n = 0; n < 2; ++n) r.uv[n] = ToHalf(FromHalf(a.uv[n]) * u + FromHalf(b.uv[n]) * v + FromHalf(c.uv[n]) * w);
        const Vec t = Direction(a.tangent) * u + Direction(b.tangent) * v + Direction(c.tangent) * w; const Vec d = Unit(t, Direction(r.tangent));
        r.tangent[0] = ToByte(d.x); r.tangent[1] = ToByte(d.y); r.tangent[2] = ToByte(d.z); return r;
    };
    const auto share = [&](unsigned place) { return in.fixed[place] ? 0.f : 1.f; };
    for (size_t n = 0; n < in.vertices.size(); ++n) { const unsigned p = in.point[n]; emit(in.place[p], in.normal[p], share(p), in.vertices[n]); }
    std::unordered_map<std::uint32_t, std::uint32_t> edges;  // pair of vertices -> first of its new vertices
    const auto edge = [&](unsigned a, unsigned b, unsigned at) {  // at: 1 to split - 1, from a
        const bool turn = a > b; const unsigned v0 = turn ? b : a, v1 = turn ? a : b;
        const auto found = edges.try_emplace(v0 << 16 | v1, static_cast<std::uint32_t>(out.vertices.size()));
        if (found.second) {
            // Computed from the lower place to the higher one: both sides get the same bits.
            const bool other = in.point[v0] > in.point[v1]; const unsigned p = in.point[other ? v1 : v0], q = in.point[other ? v0 : v1];
            const bool line = p == q || in.flat.count({p, q}); const Vec P = in.place[p], Q = in.place[q], c = control(p, q), d = control(q, p);
            for (unsigned n = 1; n < split; ++n) {
                const unsigned k = other ? split - n : n; const float t = k * step, r = (split - k) * step; const Vec flat = P * r + Q * t;
                const Vec place = line ? flat : curve(flat, P * (r * r * r) + c * (3 * r * r * t) + d * (3 * r * t * t) + Q * (t * t * t));
                const float v = n * step;
                emit(place, in.normal[p] * r + in.normal[q] * t, line ? 0.f : share(p) * r + share(q) * t, blend(in.vertices[v0], in.vertices[v1], in.vertices[v1], 1 - v, v, 0));
            }
        }
        return found.first->second + (turn ? split - at : at) - 1;
    };
    std::vector<std::uint32_t> grid((split + 1) * (split + 1));
    for (size_t n = 0; n < in.indices.size(); n += 3) {
        const unsigned a = in.indices[n], b = in.indices[n + 1], c = in.indices[n + 2], A = in.point[a], B = in.point[b], C = in.point[c];
        const Vec p = in.place[A], q = in.place[B], r = in.place[C];
        const auto side = [&](unsigned from, unsigned to) { const bool line = from == to || in.flat.count({(std::min)(from, to), (std::max)(from, to)}); return line ? in.place[from] * (2 / 3.f) + in.place[to] * (1 / 3.f) : control(from, to); };
        const Vec ab = side(A, B), ba = side(B, A), bc = side(B, C), cb = side(C, B), ca = side(C, A), ac = side(A, C);
        const Vec mean = (ab + ba + bc + cb + ca + ac) * (1 / 6.f), middle = mean + (mean - (p + q + r) * (1 / 3.f)) * .5f;
        for (unsigned i = 0; i <= split; ++i) for (unsigned j = 0; j <= split - i; ++j) {  // i toward b, j toward c
            const unsigned k = split - i - j; std::uint32_t& to = grid[i * (split + 1) + j];
            if (k == split) to = a; else if (i == split) to = b; else if (j == split) to = c;
            else if (!j) to = edge(a, b, i); else if (!i) to = edge(a, c, j); else if (!k) to = edge(b, c, j);
            else {
                const float u = k * step, v = i * step, w = j * step; const Vec flat = p * u + q * v + r * w;
                const Vec round = p * (u * u * u) + q * (v * v * v) + r * (w * w * w) + ab * (3 * u * u * v) + ba * (3 * u * v * v) + bc * (3 * v * v * w) + cb * (3 * v * w * w) + ca * (3 * w * w * u) + ac * (3 * u * u * w) + middle * (6 * u * v * w);
                to = emit(curve(flat, round), in.normal[A] * u + in.normal[B] * v + in.normal[C] * w, share(A) * u + share(B) * v + share(C) * w, blend(in.vertices[a], in.vertices[b], in.vertices[c], u, v, w));
            }
        }
        for (unsigned i = 0; i < split; ++i) for (unsigned j = 0; j < split - i; ++j) {
            const auto at = [&](unsigned x, unsigned y) { return grid[x * (split + 1) + y]; };
            out.indices.insert(out.indices.end(), {at(i, j), at(i + 1, j), at(i, j + 1)});
            if (i + j + 1 < split) out.indices.insert(out.indices.end(), {at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)});
        }
    }
    if (s.lean > -1) Follow(out, s.lean);
    const size_t v = out.vertices.size(), i = out.indices.size(); out.copy_vertices = static_cast<unsigned>(v);
    out.vertices.reserve(v * in.copies); out.indices.reserve(i * in.copies);
    for (unsigned k = 1; k < in.copies; ++k) {
        for (size_t n = 0; n < v; ++n) { Vertex x = out.vertices[n]; x.position[3] = ToHalf(static_cast<float>(k)); out.vertices.push_back(x); }
        for (size_t n = 0; n < i; ++n) out.indices.push_back(static_cast<std::uint32_t>(out.indices[n] + k * v));
    }
    return true;
}

// The first frames of a world: every rock in view wants its mesh at once, so more work is allowed than later.
struct Opening {
    static constexpr unsigned Pause = 30, Frames = 90;
    unsigned pause = Pause, age = Frames;
    // Once per frame; `world`: this frame drew one.
    bool Next(bool world) {
        if (!world) { if (pause < Pause) ++pause; return false; }
        if (pause >= Pause) age = 0; else if (age < Frames) ++age;
        pause = 0; return age < Frames;
    }
};

// The same part of the denser mesh for a draw of the original; false: that draw cannot be served.
struct Range { std::uint32_t minimum = 0, vertices = 0, first = 0, triangles = 0; };
inline bool Map(unsigned copies, unsigned split, unsigned copy_vertices, unsigned source_vertices, unsigned source_indices, int base, std::uint32_t vertices, std::uint32_t minimum, std::uint32_t first, std::uint32_t triangles, Range& out) {
    if (base || minimum || first % source_indices || !triangles || triangles * 3 % source_indices) return false;
    const std::uint32_t start = first / source_indices, count = triangles * 3 / source_indices;
    if (start + count > copies || vertices < (start + count) * source_vertices) return false;
    out = {0, (start + count) * copy_vertices, first * split * split, triangles * split * split};
    return true;
}
}
