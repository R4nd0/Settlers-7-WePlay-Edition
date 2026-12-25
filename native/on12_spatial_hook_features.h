// Part of on12_spatial_hook.cpp: the registered features (docs/ON12-HOOK-MODULES.md).
// A new one: include its file here and name it in the list. It may use every
// module above this file, and no other file of the hook needs a change.
#pragma once
#include "on12_hook_feature.h"
#include "on12_spatial_hook_effects.h"
#include "on12_spatial_hook_farground.h"
#include "on12_spatial_hook_cloth.h"
#include "on12_spatial_hook_foliage.h"
#include "on12_spatial_hook_geometry.h"
#include "on12_spatial_hook_materials.h"
#include "on12_spatial_hook_remaster.h"
#include "on12_spatial_hook_roads.h"
#include "on12_spatial_hook_sun_mask.h"
#include "on12_spatial_hook_ui.h"
#include "on12_spatial_hook_units.h"
#include "on12_spatial_hook_water.h"

namespace {
// The sun mask comes first: it reads what the game has bound, before another feature changes it.
using Features=On12Graphics::HookFeatures<SunMaskFeature,MaterialFeature,RemasterFeature,WaterFeature,FoliageFeature,EffectsFeature,RoadFeature,ClothFeature,UnitsFeature,FarGroundFeature,GeometryFeature,UiFeature>;
}
