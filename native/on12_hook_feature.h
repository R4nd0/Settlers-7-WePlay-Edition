// Extension point of the On12 host hook (docs/ON12-HOOK-MODULES.md, "Adding a feature").
#pragma once
#include <d3d9.h>
#include <iosfwd>

namespace On12Graphics {
struct ReconstructionSceneSettings;
// A feature derives from this and hides what it needs; everything is resolved
// at compile time, so an unused function costs nothing.
struct HookFeature {
    // Every tenth Present, after the host's own commands: read the switch file.
    static void Command()noexcept{}
    // Every Present and every applied state block: bindings may be gone, set them again.
    static void Rebind()noexcept{}
    // The finished scene goes to the worker: add what the feature hands over.
    static void Scene(ReconstructionSceneSettings&)noexcept{}
    // Live report: append ,"key":value pairs.
    static void Report(std::ostringstream&){}
    // Before Reset: release every Direct3D object that Reset or the device's end forbids.
    static void Release(IDirect3DDevice9*)noexcept{}
    // Before the device goes for good: Release, and never start again.
    static void Stop(IDirect3DDevice9*)noexcept{}
    // Lives around the game's draw call (SceneDraw, SceneDrawIndexed), after the
    // host has classified the draw by the game's own shaders. Runs for each of
    // several thousand draws: test the own switch first, inline, and return.
    struct Draw{explicit Draw(IDirect3DDevice9*)noexcept{}};
};
// Runs in list order; what a Draw changed is put back in reverse order.
template<class... Feature> struct HookFeatures {
    static void Command()noexcept{(Feature::Command(),...);}
    static void Rebind()noexcept{(Feature::Rebind(),...);}
    static void Scene(ReconstructionSceneSettings& handover)noexcept{(Feature::Scene(handover),...);}
    static void Report(std::ostringstream& text){(Feature::Report(text),...);}
    static void Release(IDirect3DDevice9* device)noexcept{(Feature::Release(device),...);}
    static void Stop(IDirect3DDevice9* device)noexcept{(Feature::Stop(device),...);}
    template<class T> struct Around:T::Draw{explicit Around(IDirect3DDevice9* d)noexcept:T::Draw(d){}};
    struct Draw:Around<Feature>...{explicit Draw(IDirect3DDevice9* d)noexcept:Around<Feature>(d)...{}Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;};
};
}
