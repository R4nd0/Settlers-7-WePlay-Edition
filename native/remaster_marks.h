// Which quads of the interface stand in the world: the goods over carriers and stores (docs/REMASTER-UI.md).
//
// The game places them anew in each frame at the projected place of their owner, so generated
// frames have to move them with the world and not hold them still like the rest of the interface.
// They come right after the picture of the world and the panel in the lower left corner. The scan
// ends at the first quad that is none of these; whatever it does not know stays interface.
#pragma once
#include "remaster_ui.h"

namespace RemasterUi {
struct Range { UINT first = 0, count = 0; };  // in triangles, relative to the draw

class Marks {
    std::uint64_t frame = 0;
    bool open = false, after = false;  // still before the first unknown quad; the last quad belonged to a mark
    float left = 0, top = 0, side = 0;
public:
    bool Open(std::uint64_t now) { if (frame != now) { frame = now; open = true; after = false; } return open; }

    // One batch of the frame in the order of its draws. The game's screen always has 1200 lines; goods are 25 of them.
    void Scan(const Vertex* v, UINT quads, UINT wide, UINT tall, std::vector<Range>& out) {
        out.clear();
        const float unit = static_cast<float>(tall) / 1200, size = 25 * unit;
        for (UINT n = 0; open && n < quads; ++n, v += Corners) {
            float x0 = v[0].x, x1 = x0, y0 = v[0].y, y1 = y0;
            for (UINT k = 1; k < Corners; ++k) { x0 = (std::min)(x0, v[k].x); x1 = (std::max)(x1, v[k].x); y0 = (std::min)(y0, v[k].y); y1 = (std::max)(y1, v[k].y); }
            const float w = x1 - x0, h = y1 - y0;
            const bool world = !v[0].program && x0 <= 0 && y0 <= 0 && x1 >= static_cast<float>(wide) - 2 && y1 >= static_cast<float>(tall) - 2;
            const bool corner = x1 <= 190 * unit && y0 >= static_cast<float>(tall) - 110 * unit;
            const bool good = !v[0].program && !v[0].sine && v[0].cosine == One && std::fabs(w - size) <= 1.01f && std::fabs(h - size) <= 1.01f;
            // The number of a stack stands right of its picture, in the same line.
            const bool number = after && v[0].program == 1 && x0 >= left && x1 <= left + 90 * unit && y0 >= top - 10 * unit && y1 <= top + side + 10 * unit;
            if (world || corner) { after = false; continue; }
            if (!good && !number) { open = false; break; }
            if (good) { left = x0; top = y0; side = h; after = true; }
            if (!out.empty() && out.back().first + out.back().count == n * 2) out.back().count += 2; else out.push_back({n * 2, 2});
        }
    }
};
}
