// Sampler 11 is shared by the remaster parts that draw ground and objects: too few samplers are free for one each.
// Every part binds its texture once a frame, so it must notice when another part has bound its own since.
#pragma once
namespace RemasterSlots { inline const void* sampler11 = nullptr; }
