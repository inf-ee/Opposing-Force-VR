
#include <string>

#include "hud.h"
#include "cl_util.h"
#include "ammohistory.h"
#include "openvr/openvr.h"
#include "VRInput.h"

#include "VRWeaponWheel.h"

extern WEAPON* gpActiveSel;

namespace
{
WEAPON* g_pHolsteredWeapon{nullptr};

void HolsterWeapon()
{
	if (gHUD.m_Ammo.m_pWeapon)
	{
		// Select hand
		ServerCmd("weapon_barehand");
		PlaySound("common/wpn_select.wav", 1);
		g_pHolsteredWeapon = gHUD.m_Ammo.m_pWeapon;
		gHUD.m_Ammo.m_pWeapon = nullptr;
	}
}

void SelectWeapon(WEAPON* weapon)
{
	if (weapon == gHUD.m_Ammo.m_pWeapon)
		return;

	g_pHolsteredWeapon = nullptr;
	gpActiveSel = weapon;
	gHUD.m_iKeyBits |= IN_ATTACK;
	gHUD.m_Ammo.Think();
}

#ifndef MAX_COMMAND_SIZE
#define MAX_COMMAND_SIZE 256
#endif

} // namespace

namespace VR
{
namespace Input
{
void Weapons::HandleFire(const vr::InputDigitalActionData_t& data, const std::string& action)
{
	const auto role = g_vrInput.GetRole(data.activeOrigin);
	if (data.bChanged || !data.bState || !data.bActive)
		g_vrInput.SetFiring(role, data.bActive && data.bState && !WeaponWheel::IsOpen());

	// BSVR start
	// When SteamVR takes the input (dashboard), the release comes as inactive with no controller, so the hand
	// can't be checked. Release anyway, or the weapon keeps firing until the trigger is pressed again.
	if (data.bChanged && !data.bActive)
	{
		EngineClientCmd("-attack");
		return;
	}
	// BSVR end

	if (!g_vrInput.IsWeapon(role) || (WeaponWheel::IsOpen() && data.bState))
		return;

	if (data.bChanged)
	{
		if (data.bActive && data.bState)
		{
			EngineClientCmd("+attack");
		}
		else
		{
			EngineClientCmd("-attack");
		}
	}
}

void Weapons::HandleAltFire(const vr::InputDigitalActionData_t& data, const std::string& action)
{
	// BSVR start
	// Same as in HandleFire: a release when SteamVR takes the input comes with no controller
	if (data.bChanged && !data.bActive)
	{
		EngineClientCmd("-attack2");
		return;
	}
	// BSVR end

	if (!g_vrInput.IsWeapon(g_vrInput.GetRole(data.activeOrigin)) || (WeaponWheel::IsOpen() && data.bState))
		return;

	if (data.bChanged)
	{
		if (data.bActive && data.bState)
		{
			EngineClientCmd("+attack2");
		}
		else
		{
			EngineClientCmd("-attack2");
		}
	}
}

void Weapons::HandleReload(const vr::InputDigitalActionData_t& data, const std::string& action)
{
	if (data.bChanged)
	{
		if (data.bActive && data.bState)
			EngineClientCmd("+reload");
		else
			EngineClientCmd("-reload");
	}
}

void Weapons::HandleHolster(const vr::InputDigitalActionData_t& data, const std::string& action)
{
	if (data.bActive && data.bState && data.bChanged)
	{
		if (gHUD.m_Ammo.m_pWeapon)
		{
			HolsterWeapon();
		}
		else if (g_pHolsteredWeapon)
		{
			// Select holstered weapon
			gpActiveSel = gHUD.m_Ammo.m_pWeapon = g_pHolsteredWeapon;
			g_pHolsteredWeapon = nullptr;
			gHUD.m_iKeyBits |= IN_ATTACK;
			gHUD.m_Ammo.Think();
		}
		else
		{
			// No holstered weapon, select any weapon
			gHUD.m_Ammo.UserCmd_NextWeapon();
			gHUD.m_iKeyBits |= IN_ATTACK;
			gHUD.m_Ammo.Think();
		}
	}
}

void Weapons::HandleNext(const vr::InputDigitalActionData_t& data, const std::string& action)
{
	if (data.bActive && data.bState && data.bChanged)
	{
		if (gHUD.m_Ammo.IsCurrentWeaponLastWeapon())
		{
			HolsterWeapon();
		}
		else
		{
			gHUD.m_Ammo.UserCmd_NextWeapon();
			gHUD.m_iKeyBits |= IN_ATTACK;
			gHUD.m_Ammo.Think();
		}
	}
}

void Weapons::HandlePrevious(const vr::InputDigitalActionData_t& data, const std::string& action)
{
	if (data.bActive && data.bState && data.bChanged)
	{
		if (gHUD.m_Ammo.IsCurrentWeaponFirstWeapon())
		{
			HolsterWeapon();
		}
		else
		{
			gHUD.m_Ammo.UserCmd_PrevWeapon();
			gHUD.m_iKeyBits |= IN_ATTACK;
			gHUD.m_Ammo.Think();
		}
	}
}

void Weapons::HandleSelect(const vr::InputDigitalActionData_t& data, const std::string& action)
{
	// When SteamVR takes the input (dashboard) or the controller goes away, the release comes as inactive.
	// An unbound action is inactive all the time but never reports a change, so it doesn't close the wheel.
	if (data.bChanged && !data.bActive)
	{
		WeaponWheel::Close();
		return;
	}

	if (data.bActive && data.bChanged)
		WeaponWheel::SetButton(data.bState);
}

void Weapons::UpdateSelection(vr::TrackedDeviceIndex_t controller, const Positions& positions)
{
	// All actions have been polled. Stop both attacks even if the trigger
	// was pressed earlier in the same frame. A fresh press is needed afterwards.
	const bool wasOpen = WeaponWheel::IsOpen();
	const auto selection = WeaponWheel::Update(controller, positions);
	if (!wasOpen && WeaponWheel::IsOpen())
	{
		EngineClientCmd("-attack");
		EngineClientCmd("-attack2");
		g_vrInput.SetFiring(CVAR_GET_FLOAT("vr_lefthand_mode") != 0.f ? vr::TrackedControllerRole_LeftHand : vr::TrackedControllerRole_RightHand, false);
	}

	using Action = WeaponWheel::Selection::Action;
	switch (selection.action)
	{
	case Action::QuickSwap:
		if (!gHUD.m_Ammo.m_pWeapon)
		{
			if (!g_pHolsteredWeapon)
			{
				// After loading a save, only the server knows the last item.
				ServerCmd("lastinv");
				break;
			}
			if (g_pHolsteredWeapon->iId <= 0 || !gHUD.HasWeapon(g_pHolsteredWeapon->iId) || !gWR.HasAmmo(g_pHolsteredWeapon))
				return;
			SelectWeapon(g_pHolsteredWeapon);
			break;
		}
		[[fallthrough]];
	case Action::Holster:
		if (!gHUD.m_Ammo.m_pWeapon)
			return;
		HolsterWeapon();
		break;
	case Action::Equip:
		if (selection.weapon == gHUD.m_Ammo.m_pWeapon)
			return;
		SelectWeapon(selection.weapon);
		break;
	case Action::Cancel:
		return;
	}
	g_vrInput.WheelFeedback(true);
}
} // namespace Input
} // namespace VR
