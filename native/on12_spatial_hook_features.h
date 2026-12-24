// Part of on12_spatial_hook.cpp: the registered features (docs/ON12-HOOK-MODULES.md).
// A new one: include its file here and name it in the list. It may use every
// module above this file, and no other file of the hook needs a change.
#pragma once
#include "on12_hook_feature.h"
#include "on12_spatial_hook_materials.h"
#include "on12_spatial_hook_remaster.h"
#include "on12_spatial_hook_sun_mask.h"

namespace {
using Features=On12Graphics::HookFeatures<MaterialFeature,RemasterFeature,SunMaskFeature>;
}
