// Denser rock meshes without a game or a device: cracks, limits, order, bad input.
// on12_spatial_hook_geometry_test.exe [vertices.bin indices.bin ...] also takes private copies of the game's buffers.
#include "on12_spatial_hook_geometry_mesh.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
using namespace RemasterGeometry;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("failed line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

using Place = std::array<std::uint16_t, 3>;
static Place At(const Vertex& v) { Place p; for (int n = 0; n < 3; ++n) p[n] = v.position[n] == 0x8000 ? 0 : v.position[n]; return p; }
// Edges that do not have exactly one triangle on each side, of the first copy.
template<class Index> static std::set<std::pair<Place, Place>> Open(const std::vector<Vertex>& v, const Index* indices, size_t count) {
    std::map<std::pair<Place, Place>, int> balance;
    for (size_t n = 0; n < count; ++n) {
        const Place a = At(v[indices[n]]), b = At(v[indices[n % 3 == 2 ? n - 2 : n + 1]]);
        if (a != b) balance[{std::min(a, b), std::max(a, b)}] += a < b ? 1 : -1;
    }
    std::set<std::pair<Place, Place>> open; for (const auto& e : balance) if (e.second) open.insert(e.first); return open;
}
static double Away(Vec p, const Source& s) {  // distance to the nearest original triangle's plane part, coarse: samples
    double best = 1e9;
    for (size_t t = 0; t < s.indices.size(); t += 3) {
        const Vec a = s.place[s.point[s.indices[t]]], b = s.place[s.point[s.indices[t + 1]]], c = s.place[s.point[s.indices[t + 2]]];
        for (int i = 0; i <= 8; ++i) for (int j = 0; i + j <= 8; ++j) best = std::min(best, double(Length(a * ((8 - i - j) / 8.f) + b * (i / 8.f) + c * (j / 8.f) - p)));
    }
    return best;
}
static void Whole(const std::vector<Vertex>& vertices, const std::vector<std::uint16_t>& indices, const char* name, bool closed) {
    Source s; if (!Read(vertices.data(), vertices.size(), indices.data(), indices.size(), s)) { std::printf("%s: not read\n", name); ++failures; return; }
    const auto before = Open(s.vertices, s.indices.data(), s.indices.size());
    CHECK(!closed || before.empty());
    for (unsigned split = 2; split <= MostSplit; ++split) {
        Mesh m; const auto t0 = std::chrono::steady_clock::now(); CHECK(Refine(s, split, Settings{}, m));
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const size_t one = s.indices.size() * split * split;
        CHECK(m.indices.size() == one * s.copies && m.vertices.size() == size_t(m.copy_vertices) * s.copies);
        CHECK(m.Bytes() <= Estimate(s, split) + s.copies * one * 2);
        for (const auto i : m.indices) if (i >= m.vertices.size()) { CHECK(!"index"); break; }
        // No crack: every open edge of the result lies on an open edge of the original, whose line is kept.
        const auto after = Open(m.vertices, m.indices.data(), one);
        if (before.empty() ? !after.empty() : after.size() > before.size() * split) { std::printf("%s split %u: %zu open edges, original %zu\n", name, split, after.size(), before.size()); ++failures; }
        // Copies: the same but for w.
        for (unsigned k = 1; k < s.copies; ++k) for (unsigned n = 0; n < m.copy_vertices; n += 7) { Vertex a = m.vertices[n], b = m.vertices[size_t(k) * m.copy_vertices + n]; CHECK(FromHalf(b.position[3]) == k); b.position[3] = a.position[3]; CHECK(!std::memcmp(&a, &b, sizeof a)); }
        if (split == 4) {
            double far = 0, turned = 1; const size_t step = std::max<size_t>(1, m.copy_vertices / 300);
            for (size_t n = 0; n < m.copy_vertices; n += step) { const auto& v = m.vertices[n]; far = std::max(far, Away({FromHalf(v.position[0]), FromHalf(v.position[1]), FromHalf(v.position[2])}, s)); }
            // Triangles must not fold over: the new face looks the way the old one did.
            size_t folded = 0, faces = 0; double area0 = 0, area1 = 0, lean = 0, lean0 = 0;
            for (size_t t = 0; t < s.indices.size(); t += 3) {
                const auto face = [&](const Vertex& a, const Vertex& b, const Vertex& c) { const auto P = [](const Vertex& v) { return Vec{FromHalf(v.position[0]), FromHalf(v.position[1]), FromHalf(v.position[2])}; }; const Vec p = P(a), q = P(b) - p, r = P(c) - p; return Vec{q.y * r.z - q.z * r.y, q.z * r.x - q.x * r.z, q.x * r.y - q.y * r.x}; };
                const Vec old = face(s.vertices[s.indices[t]], s.vertices[s.indices[t + 1]], s.vertices[s.indices[t + 2]]); area0 += Length(old);
                const auto leans = [](const Vec f, const Vertex& a, const Vertex& b, const Vertex& c) { return std::fabs(Dot(Unit(f), Unit(Direction(a.normal) + Direction(b.normal) + Direction(c.normal)))) < .7071f ? Length(f) : 0.f; };
                lean0 += leans(old, s.vertices[s.indices[t]], s.vertices[s.indices[t + 1]], s.vertices[s.indices[t + 2]]);
                for (size_t k = 0; k < split * split; ++k) { const size_t at = (t / 3 * split * split + k) * 3; const Vec now = face(m.vertices[m.indices[at]], m.vertices[m.indices[at + 1]], m.vertices[m.indices[at + 2]]); area1 += Length(now); lean += leans(now, m.vertices[m.indices[at]], m.vertices[m.indices[at + 1]], m.vertices[m.indices[at + 2]]); ++faces; const double c = Dot(Unit(old), Unit(now)); turned = std::min(turned, c); folded += c < -.2; }
            }
            CHECK(folded * 200 < faces);
            // Normals far from the surface draw the projected textures out into streaks.
            if (lean / area1 > lean0 / area0 + (s.size < 300 ? .06 : .025)) { std::printf("%s: normals lean over 45 degrees on %.3f of the area, original %.3f\n", name, lean / area1, lean0 / area0); ++failures; }
            const Settings set; CHECK(far < set.bulge + set.depth + set.swell + 1);
            std::printf("%s: %u triangles, %zu places, %u copies, edge %.0f, open %zu; split 4: %u vertices, %.0f KB, %.2f ms, at most %.0f cm away, %zu of %zu folded, area %.2f\n", name, s.Triangles(), s.place.size(), s.copies, s.edge, before.size(), m.copy_vertices, m.Bytes() / 1024., ms, far, folded, faces, area1 / area0);
        }
    }
}
// The most a normal leans from the mean surface around its place, as a cosine.
static float Leans(const std::vector<Vertex>& v, const std::vector<std::uint16_t>& i, float lean) {
    Source s; Mesh m; Settings set; set.lean = lean; CHECK(Read(v.data(), v.size(), i.data(), i.size(), s) && Refine(s, 6, set, m));
    const auto P = [](const Vertex& x) { return Vec{FromHalf(x.position[0]), FromHalf(x.position[1]), FromHalf(x.position[2])}; };
    std::map<std::array<std::uint16_t, 3>, Vec> sum; const size_t one = m.indices.size() / m.copies;
    for (size_t n = 0; n < one; n += 3) { const Vertex* q[3]{&m.vertices[m.indices[n]], &m.vertices[m.indices[n + 1]], &m.vertices[m.indices[n + 2]]}; const Vec a = P(*q[1]) - P(*q[0]), b = P(*q[2]) - P(*q[0]), g{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; for (const auto* x : q) { Vec& to = sum[{x->position[0], x->position[1], x->position[2]}]; to = to + g; } }
    float worst = 1; for (unsigned n = 0; n < m.copy_vertices; ++n) { const Vertex& x = m.vertices[n]; worst = std::min(worst, std::fabs(Dot(Unit(sum[{x.position[0], x.position[1], x.position[2]}]), Unit(Direction(x.normal))))); }
    return worst;
}
static void Ball(std::vector<Vertex>& v, std::vector<std::uint16_t>& i, bool hole, int around = 12, int up = 7) {  // seams like the game's: vertices double along one side
    std::vector<Vertex> one; std::vector<std::uint16_t> f;
    const auto put = [&](Vec n, float x, float y) { Vertex a{}; const float r[3]{900, 700, 1000}; const float q[3]{n.x, n.y, n.z}; for (int k = 0; k < 3; ++k) { a.position[k] = ToHalf(q[k] * r[k]); a.normal[k] = ToByte(q[k]); } a.normal[3] = 255; a.tangent[0] = 255; a.tangent[1] = a.tangent[2] = 128; a.uv[0] = ToHalf(x); a.uv[1] = ToHalf(y); std::memset(a.rest, 255, 4); one.push_back(a); };
    for (int y = 0; y <= up; ++y) for (int x = 0; x <= around; ++x) { const double p = 6.283185307 * (x % around) / around, t = 3.14159265 * y / up; const double r = y == 0 || y == up ? 0 : std::sin(t); put({float(r * std::cos(p)), float(r * std::sin(p)), float(std::cos(t))}, x / float(around), y / float(up)); }
    for (int y = 0; y < up; ++y) for (int x = 0; x < around; ++x) {
        const std::uint16_t a = std::uint16_t(y * (around + 1) + x), b = std::uint16_t(a + 1), c = std::uint16_t(a + around + 1), d = std::uint16_t(c + 1);
        if (hole && y == 3 && x == 4) continue;
        if (y) for (auto k : {a, c, b}) f.push_back(k);
        if (y < up - 1) for (auto k : {b, c, d}) f.push_back(k);
    }
    for (int k = 0; k < 8; ++k) { for (auto a : one) { a.position[3] = ToHalf(float(k)); v.push_back(a); } for (auto a : f) i.push_back(std::uint16_t(a + k * one.size())); }
}
template<class T> static std::vector<T> File(const char* path) { std::ifstream f(path, std::ios::binary); std::string s{std::istreambuf_iterator<char>(f), {}}; std::vector<T> v(s.size() / sizeof(T)); std::memcpy(v.data(), s.data(), v.size() * sizeof(T)); return v; }

int main(int count, char** arguments) {
    for (float f : {0.f, 1.f, -1.f, .5f, 1095.f, -633.f, .33740234f, 6.1e-5f, 65504.f}) CHECK(FromHalf(ToHalf(f)) == f || std::fabs(FromHalf(ToHalf(f)) - f) < 1e-6);
    CHECK(ToHalf(1e9f) == 0x7bff && ToByte(-1) == 0 && ToByte(1) == 255);
    std::vector<Vertex> v; std::vector<std::uint16_t> i; Ball(v, i, false); Whole(v, i, "ball", true);
    // Padding behind the copies, as in the game's buffers.
    auto pv = v; auto pi = i; pv.resize(v.size() + 40); pi.resize(i.size() + 5); Source s; CHECK(Read(pv.data(), pv.size(), pi.data(), pi.size(), s) && s.copies == 8 && s.vertices.size() == v.size() / 8);
    std::vector<Vertex> cv; std::vector<std::uint16_t> ci; Ball(cv, ci, false, 5, 3); Whole(cv, ci, "coarse ball", true); { const float loose = Leans(cv, ci, -1), held = Leans(cv, ci, Settings().lean); std::printf("lean: %.3f without, %.3f with the limit\n", loose, held); CHECK(loose < .9f && held > Settings().lean - .02f); }  // edges of 10 m, as the largest rocks
    std::vector<Vertex> hv; std::vector<std::uint16_t> hi; Ball(hv, hi, true); Whole(hv, hi, "ball with a hole", false);
    // Not such a mesh: one copy, an index outside, a copy that differs, not a number.
    CHECK(!Read(v.data(), v.size() / 8, i.data(), i.size() / 8, s)); CHECK(!Read(v.data(), 0, i.data(), 0, s));
    auto bad = v; bad[v.size() / 8 + 3].uv[0] ^= 1; CHECK(Read(bad.data(), bad.size(), i.data(), i.size(), s) && s.copies == 1);
    bad = v; bad[2].position[1] = 0x7e00; CHECK(!Read(bad.data(), bad.size(), i.data(), i.size(), s));
    CHECK(!Read(v.data(), v.size(), i.data(), 40, s) || s.indices.size() % 3 == 0);
    Mesh m; CHECK(Read(v.data(), v.size(), i.data(), i.size(), s) && !Refine(s, 1, Settings{}, m) && !Refine(s, MostSplit + 1, Settings{}, m));
    // Without curve and height the shape is the old one.
    Settings none; none.round = none.depth = none.swell = 0; CHECK(Refine(s, 3, none, m)); double far = 0; for (unsigned n = 0; n < m.copy_vertices; ++n) far = std::max(far, Away({FromHalf(m.vertices[n].position[0]), FromHalf(m.vertices[n].position[1]), FromHalf(m.vertices[n].position[2])}, s)); CHECK(far < 60);
    Mesh again; CHECK(Refine(s, 3, none, again) && again.indices == m.indices && !std::memcmp(again.vertices.data(), m.vertices.data(), m.vertices.size() * 24));
    Range r; CHECK(Map(8, 3, 100, 30, 90, 0, 60, 0, 0, 60, r) && r.vertices == 200 && r.triangles == 540 && !r.first); CHECK(!Map(8, 3, 100, 30, 90, 1, 60, 0, 0, 60, r)); CHECK(!Map(8, 3, 100, 30, 90, 0, 60, 0, 0, 31, r)); CHECK(!Map(1, 3, 100, 30, 90, 0, 60, 0, 0, 60, r));
    CHECK(Split(430, 70) == 6 && Split(60, 70) == 1 && Split(1e6f, 70) == MostSplit);
    for (int n = 1; n + 1 < count; n += 2) { const std::string name(arguments[n]); Whole(File<Vertex>(arguments[n]), File<std::uint16_t>(arguments[n + 1]), name.substr(name.find_last_of("/\\") + 1, 9).c_str(), false); }
    // More work only in the first frames of a world, and not again after a short pause.
    Opening o; int open = 0; for (int n = 0; n < 40; ++n) CHECK(!o.Next(false));
    for (int n = 0; n < 200; ++n) open += o.Next(true); CHECK(open == int(Opening::Frames));
    for (int n = 0; n < int(Opening::Pause) - 1; ++n) o.Next(false); CHECK(!o.Next(true));
    for (int n = 0; n < int(Opening::Pause); ++n) o.Next(false); CHECK(o.Next(true)); CHECK(Opening().Next(true));
    std::printf(failures ? "%d checks failed\n" : "geometry: all checks passed\n", failures); return failures ? 1 : 0;
}
