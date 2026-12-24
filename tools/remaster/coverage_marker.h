// Lab only (tools/remaster/coverage.py picture copies it into a private host build): paints
// every known draw program in the flat colour of its class and counts its draws. Never part
// of a payload. Switch: on12-marker.private.command, four 32-bit values 16, 1, sequence, 0 or 1.
#pragma once
#include <fstream>
#include <map>

namespace {
struct Marker {
    struct Entry { RemasterMaterial::ComPtr<IDirect3DVertexShader9> vertex; RemasterMaterial::ComPtr<IDirect3DPixelShader9> pixel, flat; std::uint32_t row = 0; };
    std::map<std::pair<RemasterMaterial::Key, RemasterMaterial::Key>, std::pair<std::uint32_t, std::uint32_t>> table;  // program, row
    std::vector<std::vector<DWORD>> code;
    std::vector<RemasterMaterial::ComPtr<IDirect3DPixelShader9>> made;
    std::map<std::pair<void*, void*>, Entry> seen;  // the references keep the addresses unique
    RemasterMaterial::ComPtr<IDirect3DPixelShader9> saved;
    std::vector<std::uint64_t> draws;
    std::uint64_t unknown = 0;
    unsigned failed = 0;
    DWORD sequence = 0;
    bool active = false, opened = false;

    void Open() {
        using namespace RemasterMaterial;
        opened = true;
        std::ifstream file(directory + L"\\on12-marker.private.bin", std::ios::binary);
        const std::vector<char> raw((std::istreambuf_iterator<char>(file)), {});
        FileHeader h{};
        if (raw.size() < sizeof h) return;
        std::memcpy(&h, raw.data(), sizeof h);
        const char* body = raw.data() + sizeof h;
        const size_t size = raw.size() - sizeof h, start = size_t(h.pairs) * sizeof(FilePair), data = start + size_t(h.programs) * sizeof(FileProgram);
        Key hash{};
        if (std::memcmp(h.magic, "S7MATRL1", 8) || h.pairs > 4096 || h.programs > 4096 || h.bytes != size || data > size || !Hash(body, size, hash) || hash != h.body) return;
        for (std::uint32_t n = 0; n < h.programs; ++n) {
            FileProgram p{}; std::memcpy(&p, body + start + n * sizeof p, sizeof p);
            if (p.bytes < 8 || p.bytes % 4 || p.offset > size - data || p.bytes > size - data - p.offset) return;
            code.emplace_back(p.bytes / 4); std::memcpy(code.back().data(), body + data + p.offset, p.bytes);
        }
        for (std::uint32_t n = 0; n < h.pairs; ++n) {
            FilePair p{}; std::memcpy(&p, body + n * sizeof p, sizeof p);
            if (p.program < h.programs) table[{p.vertex, p.pixel}] = {p.program, n};
        }
        made.resize(code.size()); draws.assign(h.pairs, 0);
    }
    bool Begin(IDirect3DDevice9* device, IDirect3DVertexShader9* vertex, IDirect3DPixelShader9* pixel) {
        const auto address = std::make_pair(static_cast<void*>(vertex), static_cast<void*>(pixel));
        auto known = seen.find(address);
        if (known == seen.end()) {
            Entry e; e.vertex = vertex; e.pixel = pixel;
            RemasterMaterial::Key v{}, p{};
            const auto row = RemasterMaterial::Identity(vertex, v) && RemasterMaterial::Identity(pixel, p) ? table.find({v, p}) : table.end();
            if (row != table.end()) {
                auto& flat = made[row->second.first];
                if (!flat && FAILED(device->CreatePixelShader(code[row->second.first].data(), &flat))) ++failed;
                e.flat = flat; e.row = row->second.second;
            }
            known = seen.emplace(address, std::move(e)).first;
        }
        if (!known->second.flat) { ++unknown; return false; }
        saved.Reset();
        if (FAILED(device->GetPixelShader(&saved)) || !saved || FAILED(device->SetPixelShader(known->second.flat.Get()))) return false;
        ++draws[known->second.row];
        return true;
    }
    void Release() { saved.Reset(); seen.clear(); for (auto& m : made) m.Reset(); }
};
Marker& marker = *new Marker;  // never destroyed, as the other features

struct MarkerFeature : On12Graphics::HookFeature {
    static void Command() noexcept {
        if (stopped || stopping) return;
        struct Packet { DWORD size = 16, version = 1, sequence = 0, enabled = 0; } packet;
        if (!ReadCommand(L"on12-marker.private.command", packet) || packet.enabled > 1 || packet.sequence <= marker.sequence) return;
        marker.sequence = packet.sequence;
        try { if (packet.enabled && !marker.opened) marker.Open(); } catch (...) { marker.table.clear(); }
        marker.active = packet.enabled && !marker.table.empty();
    }
    static void Release(IDirect3DDevice9*) noexcept { marker.Release(); }
    static void Stop(IDirect3DDevice9*) noexcept { marker.active = false; marker.Release(); }
    static void Report(std::ostringstream& text) {
        text << ",\"marker_sequence\":" << marker.sequence << ",\"marker_active\":" << marker.active << ",\"marker_failed\":" << marker.failed
             << ",\"marker_unknown\":" << marker.unknown << ",\"marker_presents\":" << presents << ",\"marker_draws\":[";
        for (size_t n = 0; n < marker.draws.size(); ++n) text << (n ? "," : "") << marker.draws[n];
        text << "]";
    }
    struct Draw {
        bool painted = false;
        explicit Draw(IDirect3DDevice9* d) noexcept {
            if (!marker.active || ForeignTarget() || !SceneGeometryDraw(d)) return;
            try {
                Guard guard; Scope scope; Bound<IDirect3DVertexShader9> vs; Bound<IDirect3DPixelShader9> ps;
                if (SceneColourDraw(d, vs, ps)) painted = marker.Begin(context->NativeDevice(), vs.Get(), ps.Get());
            } catch (...) { marker.active = false; }
        }
        ~Draw() { if (painted) { Guard guard; Scope scope; context->NativeDevice()->SetPixelShader(marker.saved.Get()); } }
        Draw(const Draw&) = delete; Draw& operator=(const Draw&) = delete;
    };
};
}
