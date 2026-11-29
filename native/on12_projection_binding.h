#pragma once
#include "on12_scene_projection.h"

namespace On12Graphics {
inline unsigned ProjectionRegisterForShader(const void* opaque,size_t bytes){
    return SceneProjectionRegister(opaque,bytes);
}
}
