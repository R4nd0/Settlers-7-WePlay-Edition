#pragma once
#include "on12_native_motion_packet.h"

namespace On12NativeMotion {
// Separate fixed-size export: legacy 4536-byte automatic submissions keep their
// existing one-snapshot ABI. All references are retained local device resources;
// the consumer independently checks current colour and exact original shaders.
struct ColourAutomatic {
    DWORD size=4624,version=1;Automatic automatic;
    std::uint64_t reactive_output12=0,colour12=0;
    std::array<unsigned char,32> vertex_key{},pixel_key{};
};
static_assert(sizeof(ColourAutomatic)==4624&&offsetof(ColourAutomatic,automatic)==8&&offsetof(ColourAutomatic,reactive_output12)==4544,"Colour-motion fixed submission ABI");
inline bool Valid(const ColourAutomatic& input)noexcept {
    if(input.size!=sizeof(input)||input.version!=1||!Valid(input.automatic)||input.automatic.kind!=AutomaticDraw
        ||input.automatic.projection!=12||input.automatic.confidence!=1||!input.reactive_output12||!input.colour12
        ||input.reactive_output12==input.colour12||input.reactive_output12==input.automatic.output12||input.colour12==input.automatic.output12)return false;
    bool vertex=false,pixel=false;for(auto b:input.vertex_key)vertex|=b!=0;for(auto b:input.pixel_key)pixel|=b!=0;return vertex&&pixel;
}
DWORD Queue(ColourAutomatic&);
}
