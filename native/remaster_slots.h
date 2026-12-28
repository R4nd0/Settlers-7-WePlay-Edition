// Sampler 11 is shared by the remaster parts that draw ground and objects: too few samplers are free for one each.
// Every part binds its texture once a frame, so it must notice when another part has bound its own since.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d9.h>
#include <cmath>
#include <cstring>
namespace RemasterSlots {
inline const void* sampler11 = nullptr;
inline const void* sampler15 = nullptr;  // the same for the colour map of the landscape: grass and roads (water borrows it for one draw and gives it back)
// The game's colour picture of the whole map, as the distant ground has it. Held by the far ground until its Release.
inline IDirect3DBaseTexture9* landscape = nullptr;
inline float ground_light[2] = {1, 1};  // the terrain's own factors of sky light and sunlight, seen with it
// Place in it = first two + last two * place in the map's normals. The second row the same without the turn of a picture that
// follows the camera: 0 to 1 is the part of the map it shows.
inline float landscape_place[2][4] = {{0, 0, 1, 1}, {0, 0, 1, 1}};
}

// The colour of the season (docs/REMASTER-FARGROUND.md, "One colour near and far"). The game tints only the layers of
// grass, forest and ivy, which end between 150 and 192 m; the base ground never gets it. The remaster gives layers, base
// ground and the last grass the same tint from the same place of the colour map. The tint is only known at the draw of a
// layer, so it is read there once a frame and kept: the base ground of the next frame has it before its layers come.
// c186 bare ground, c187 grass, both ready to add; w of the first 1: known,
// w of the second the camera's height of this frame (the layers draw steep ground from the side with it). No other program uses them.
namespace RemasterSeason {
constexpr UINT FirstConstant = 186, GameRegion = 66, GameScale = 68, GameSeasons = 120, GameEye = 16;
inline float tint[2][4]{};
inline bool wanted = true, seen = false;
inline bool Bind(IDirect3DDevice9* device) {
    const float none[2][4]{};
    return SUCCEEDED(device->SetPixelShaderConstantF(FirstConstant, wanted ? tint[0] : none[0], 2));
}
// device: at a draw of the game's ground layers. Constants that do not belong to the terrain change nothing.
inline bool See(IDirect3DDevice9* device) {
    if (seen) return true;
    float ground[3][4]{}, colour[2][4]{}, eye[4]{};
    if (FAILED(device->GetVertexShaderConstantF(GameRegion, ground[0], 3)) || FAILED(device->GetVertexShaderConstantF(GameSeasons, colour[0], 2)) || FAILED(device->GetVertexShaderConstantF(GameEye, eye, 1))) return true;
    const float (&region)[4] = ground[0], (&scale)[4] = ground[GameScale - GameRegion];
    if (!(region[0] >= 1 && region[0] <= region[1] && region[1] <= 256 && region[2] >= 100 && region[2] == region[3]) || !(std::fabs(scale[0] * region[1] - 1) < 1e-4f)) return true;
    float next[2][4]{};
    for (int n = 0; n < 2; ++n) for (int c = 0; c < 3; ++c) {
        if (!(colour[n][c] >= 0 && colour[n][c] <= 1)) return true;
        next[n][c] = (colour[n][c] - .5f) * .5f;  // as the game's own GetBaseColor
    }
    next[0][3] = 1; next[1][3] = std::isfinite(eye[2]) ? eye[2] : 0; seen = true;
    if (!std::memcmp(next, tint, sizeof next)) return true;
    std::memcpy(tint, next, sizeof next);
    return Bind(device);
}
}
