#pragma once

struct WEAPON;
struct ControllerModelData;

class Positions;

namespace VR
{
namespace WeaponWheel
{
struct Selection
{
	enum class Action
	{
		Cancel,
		Holster,
		QuickSwap,
		Equip
	};
	Action action = Action::Cancel;
	WEAPON* weapon = nullptr;
};

// Queue the button edge until the current frame's tracking poses are available.
void SetButton(bool down);
void Close();
bool IsOpen();
Selection Update(unsigned int controller, const Positions& positions);

// Temporary weapon-hand model for both eyes. Null keeps the equipped model.
const ControllerModelData* GetPreview();

// Draws the wheel (call while rendering the HUD)
void Render();
} // namespace WeaponWheel
} // namespace VR
