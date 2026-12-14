#pragma once

#include "vr/VRShared.h"

class VRHelper;
class VRRenderer;

namespace VR::Scope
{
// Begin requests one extra world view. Finish restores the engine state
// before the first eye, then Draw puts the same image on each eye's lens.
bool Begin(VRHelper& helper, VREyeMode eyes, bool playerView);
bool Rendering();
void ApplyView(float* origin, float* angles);
void Finish();
void Draw(VRRenderer& renderer);
void Reset();
}
