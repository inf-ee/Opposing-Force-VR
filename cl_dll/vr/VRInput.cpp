
#include <filesystem>
#include <string>
#include <fstream>
#include <cctype>
#include <regex>
#include <algorithm>

namespace
{
// For some reason the compiler finds a wrong isspace when we use std::isspace directly as predicate in std::find,
// so we wrap it here
// in addition, std::isspace asserts in debug if a character is out of range, so we catch this here
bool IsSpace(const int c)
{
	try
	{
		if (c >= -1 && c <= 255)
		{
			return 0 != std::isspace(c);
		}
	}
	catch (...)
	{
	}
	return false;
}

static inline void TrimString(std::string& s)
{
	s.erase(s.begin(), std::find_if_not(s.begin(), s.end(), IsSpace));
	s.erase(std::find_if_not(s.rbegin(), s.rend(), IsSpace).base(), s.end());
}
}

#include "hud.h"
#include "cl_util.h"
#include "VRInput.h"
#include "pm_defs.h"

#include "VRCommon.h"
#include "VRRenderer.h"
#include "VRHelper.h"
#include "VRWeaponWheel.h"

VRInput g_vrInput;

// used by client weapon prediction code
void VRRegisterRecoil(float intensity)
{
	g_vrInput.recoilintensity = intensity;
}

void VRInput::Init()
{
	std::filesystem::path absoluteManifestPath = GetPathFor("/actions/actions.manifest");

	if (std::filesystem::exists(absoluteManifestPath))
	{
		vr::EVRInputError result = vr::VRInput()->SetActionManifestPath(absoluteManifestPath.string().data());
		if (result == vr::VRInputError_None)
		{
			LoadCustomActions();
			RegisterActionSets();
		}
		else
		{
			gEngfuncs.Con_DPrintf("Error: Couldn't load %s. (Error code: %i)\n", absoluteManifestPath.string().c_str(), result);
		}
	}
	else
	{
		gEngfuncs.Con_DPrintf("Error: %s doesn't exist.\n", absoluteManifestPath.string().c_str());
	}
}

void VRInput::LoadCustomActions()
{
	std::filesystem::path absoluteCustomActionsPath = GetPathFor("/actions/customactions.cfg");
	if (std::filesystem::exists(absoluteCustomActionsPath))
	{
		std::ifstream infile(absoluteCustomActionsPath);
		int lineNum = 0;
		std::string line;
		while (std::getline(infile, line))
		{
			lineNum++;
			TrimString(line);

			// Skip empty lines
			if (line.empty())
				continue;

			// Skip comments
			if (line[0] == '#')
				continue;

			auto it = std::find_if(line.begin(), line.end(), IsSpace);
			try
			{
				if (it != line.end())
				{
					std::string customActionName = line.substr(0, std::distance(line.begin(), it));
					TrimString(customActionName);

					// action names must be whitespace only
					if (!std::regex_match(customActionName, std::regex("^[A-Za-z]+$")))
						throw 0;

					std::string customActionCommand = line.substr(std::distance(line.begin(), it), std::string::npos);
					TrimString(customActionCommand);

					// command can't be empty
					if (customActionCommand.empty())
						throw 0;

					m_customActions[customActionName].name = customActionName;
					m_customActions[customActionName].commands.push_back(customActionCommand);

					gEngfuncs.Con_DPrintf("Successfully loaded custom action %s: %s\n", customActionName.data(), customActionCommand.data());
				}
				else
				{
					throw 0;
				}
			}
			catch (...)
			{
				gEngfuncs.Con_DPrintf("Invalid custom command in /actions/customactions.cfg (line %i): %s\n", lineNum, line.data());
			}
		}
	}
}

void VRInput::RegisterActionSets()
{
	if (RegisterActionSet("haptic", false))
	{
		RegisterFeedback("haptic", "HapticVibration");
	}

	if (RegisterActionSet("poses", true))
	{
		RegisterAction("poses", "HandPoseLeft", &VR::Input::Poses::HandleHandPoseLeft, true);
		RegisterAction("poses", "HandPoseRight", &VR::Input::Poses::HandleHandPoseRight, true);
		RegisterAction("poses", "HandPointerLeft", &VR::Input::Poses::HandleHandPointerLeft, true);
		RegisterAction("poses", "HandPointerRight", &VR::Input::Poses::HandleHandPointerRight, true);
		RegisterAction("poses", "HandSkeletonLeft", &VR::Input::Poses::HandleHandSkeletonLeft, true);
		RegisterAction("poses", "HandSkeletonRight", &VR::Input::Poses::HandleHandSkeletonRight, true);
		RegisterAction("poses", "HandCurl", &VR::Input::Poses::HandleHandCurl, true, true);
		RegisterAction("poses", "TriggerPull", &VR::Input::Poses::HandleTriggerPull, true, true);
	}

	if (RegisterActionSet("move", false))
	{
		RegisterAction("move", "Move", &VR::Input::Movement::HandleMove);
		RegisterAction("move", "ContinuousTurn", &VR::Input::Movement::HandleContinuousTurn);
		RegisterAction("move", "TurnLeft", &VR::Input::Movement::HandleTurnLeft);
		RegisterAction("move", "TurnRight", &VR::Input::Movement::HandleTurnRight);
		RegisterAction("move", "Walk", &VR::Input::Movement::HandleWalk);
		RegisterAction("move", "Jump", &VR::Input::Movement::HandleJump);
		RegisterAction("move", "Crouch", &VR::Input::Movement::HandleCrouch);
	}

	// handleWhenNotInGame: the Teleport action also recenters the menu while in a menu
	if (RegisterActionSet("interact", true))
	{
		RegisterAction("interact", "Grab", &VR::Input::Interact::HandleGrab, false, true);
		RegisterAction("interact", "LegacyUse", &VR::Input::Interact::HandleLegacyUse);

		// TODO: MISSING IN VIVE BINDINGS!!!
		RegisterAction("interact", "Teleport", &VR::Input::Interact::HandleTeleport, true);

		// TODO: MISSING IN ALL BINDINGS!!!!
		RegisterAction("interact", "Flashlight", &VR::Input::Interact::HandleFlashlight);
	}

	if (RegisterActionSet("weapon", false))
	{
		RegisterAction("weapon", "Attack", &VR::Input::Weapons::HandleFire, false, true);
		RegisterAction("weapon", "Attack2", &VR::Input::Weapons::HandleAltFire, false, true);
		RegisterAction("weapon", "Next", &VR::Input::Weapons::HandleNext);
		RegisterAction("weapon", "Previous", &VR::Input::Weapons::HandlePrevious);
		RegisterAction("weapon", "Select", &VR::Input::Weapons::HandleSelect);
		RegisterAction("weapon", "Reload", &VR::Input::Weapons::HandleReload);

		RegisterAction("weapon", "Holster", &VR::Input::Weapons::HandleHolster);
	}

	if (RegisterActionSet("menu", true))
	{
		RegisterAction("menu", "ToggleVRMenu", &VR::Input::Other::HandleToggleVRMenu, true);
		RegisterAction("menu", "ClickVRMenu", &VR::Input::Other::HandleClickVRMenu, true);
	}

	if (RegisterActionSet("custom", true))
	{
		for (const auto& customAction : m_customActions)
		{
			RegisterAction("custom", customAction.first, &VR::Input::Other::HandleCustomAction, true);
		}
	}
}

bool VRInput::RegisterActionSet(const std::string& actionSet, bool handleWhenNotInGame)
{
	std::string actionSetName = "/actions/" + actionSet;
	vr::VRActionSetHandle_t handle{0};
	vr::EVRInputError result = vr::VRInput()->GetActionSetHandle(actionSetName.data(), &handle);
	if (result != vr::VRInputError_None)
	{
		gEngfuncs.Con_DPrintf("Error while trying to register input action set /actions/%s. (Error code: %i)\n", actionSet.c_str(), result);
		return false;
	}
	else
	{
		m_actionSets[actionSet].handle = handle;
		m_actionSets[actionSet].handleWhenNotInGame = handleWhenNotInGame;
		return true;
	}
}

bool VRInput::RegisterAction(const std::string& actionSet, const std::string& action, VRInputAction::DigitalActionHandler handler, bool handleWhenNotInGame, bool handAgnostic)
{
	std::string actionName = "/actions/" + actionSet + "/in/" + action;
	vr::VRActionHandle_t handle{0};
	vr::EVRInputError result = vr::VRInput()->GetActionHandle(actionName.data(), &handle);
	if (result != vr::VRInputError_None)
	{
		gEngfuncs.Con_DPrintf("Error while trying to register input action set /actions/%s. (Error code: %i)\n", actionSet.c_str(), result);
		return false;
	}
	else if (handle == vr::k_ulInvalidActionHandle)
	{
		if (actionSet == "custom")
		{
			gEngfuncs.Con_DPrintf("Error while trying to register input action set /actions/%s. The action doesn't exist! (Did you define a custom action in customactions.cfg, but forgot to add it to actions.manifest?)\n", actionSet.c_str(), result);
		}
		else
		{
			gEngfuncs.Con_DPrintf("Error while trying to register input action set /actions/%s. The action doesn't exist!\n", actionSet.c_str(), result);
		}
		return false;
	}
	else
	{
		m_actionSets[actionSet].actions[action] = VRInputAction{action, handle, handler, handleWhenNotInGame, handAgnostic};
		return true;
	}
}

bool VRInput::RegisterAction(const std::string& actionSet, const std::string& action, VRInputAction::AnalogActionHandler handler, bool handleWhenNotInGame, bool handAgnostic)
{
	std::string actionName = "/actions/" + actionSet + "/in/" + action;
	vr::VRActionHandle_t handle{0};
	vr::EVRInputError result = vr::VRInput()->GetActionHandle(actionName.data(), &handle);
	if (result != vr::VRInputError_None)
	{
		gEngfuncs.Con_DPrintf("Error while trying to register input action set /actions/%s. (Error code: %i)\n", actionSet.c_str(), result);
		return false;
	}
	else
	{
		m_actionSets[actionSet].actions[action] = VRInputAction{action, handle, handler, handleWhenNotInGame, handAgnostic};
		return true;
	}
}

bool VRInput::RegisterAction(const std::string& actionSet, const std::string& action, VRInputAction::PoseActionHandler handler, bool handleWhenNotInGame, bool handAgnostic)
{
	std::string actionName = "/actions/" + actionSet + "/in/" + action;
	vr::VRActionHandle_t handle{0};
	vr::EVRInputError result = vr::VRInput()->GetActionHandle(actionName.data(), &handle);
	if (result != vr::VRInputError_None)
	{
		gEngfuncs.Con_DPrintf("Error while trying to register input action set /actions/%s. (Error code: %i)\n", actionSet.c_str(), result);
		return false;
	}
	else
	{
		m_actionSets[actionSet].actions[action] = VRInputAction{action, handle, handler, handleWhenNotInGame, handAgnostic};
		return true;
	}
}

bool VRInput::RegisterAction(const std::string& actionSet, const std::string& action, VRInputAction::SkeletalActionHandler handler, bool handleWhenNotInGame, bool handAgnostic)
{
	std::string actionName = "/actions/" + actionSet + "/in/" + action;
	vr::VRActionHandle_t handle{0};
	vr::EVRInputError result = vr::VRInput()->GetActionHandle(actionName.data(), &handle);
	if (result != vr::VRInputError_None)
	{
		gEngfuncs.Con_DPrintf("Error while trying to register input action set /actions/%s. (Error code: %i)\n", actionSet.c_str(), result);
		return false;
	}
	else
	{
		m_actionSets[actionSet].actions[action] = VRInputAction{action, handle, handler, handleWhenNotInGame, handAgnostic};
		return true;
	}
}

bool VRInput::RegisterFeedback(const std::string& actionSet, const std::string& action)
{
	std::string actionName = "/actions/" + actionSet + "/out/" + action;
	vr::VRActionHandle_t handle{0};
	vr::EVRInputError result = vr::VRInput()->GetActionHandle(actionName.data(), &handle);
	if (result != vr::VRInputError_None)
	{
		gEngfuncs.Con_DPrintf("Error while trying to register input action set /actions/%s. (Error code: %i)\n", actionSet.c_str(), result);
		return false;
	}
	else
	{
		m_actionSets[actionSet].feedbackActions[action] = handle;
		return true;
	}
}

void VRInput::WheelFeedback(bool confirmed)
{
	// A light tick while moving between cells and a firmer pulse on selection.
	FireFeedback(FeedbackType::WHEEL, confirmed ? 0.045f : 0.018f, 90.f, confirmed ? 0.45f : 0.22f);
}

void VRInput::FireFeedbacks()
{
	extern playermove_t* pmove;

	// RECOIL
	if (recoilintensity > 0.f)
	{
		FireFeedback(FeedbackType::RECOIL, 0.1f, 4.f * (std::max)(1.f, recoilintensity), (std::min)(1.f, recoilintensity));
		recoilintensity = 0.f;
	}

	// EARTHQUAKE
	if (gHUD.m_hasScreenShake)
	{
		FireFeedback(FeedbackType::EARTHQUAKE, gHUD.m_screenShakeDuration, gHUD.m_screenShakeFrequency, (std::min)(1.f, gHUD.m_screenShakeAmplitude));
		gHUD.m_hasScreenShake = false;
	}

	if (pmove)
	{
		// WATERSPLASH
		if ((pmove->oldwaterlevel == 0 && pmove->waterlevel != 0) ||
			(pmove->oldwaterlevel != 0 && pmove->waterlevel == 0))
		{
			FireFeedback(FeedbackType::WATERSPLASH, 0.5f, 2.f, 0.5f);
		}
	}

	// DAMAGE: one short pulse when health drops, stronger for bigger hits. Not tied to the damage overlay, which keeps
	// pulsing at low health. Outside the game and in the menu (loading a save, level change) there is no baseline,
	// so a health change there doesn't vibrate.
	const int health = gHUD.m_Health.m_iHealth;
	const bool isPlaying = m_isInGame && !m_isInMenu;
	if (isPlaying && m_lastHealth >= 0 && health < m_lastHealth)
	{
		const float amplitude = (std::min)(1.f, (std::max)(0.3f, (m_lastHealth - health) / 25.f));
		FireFeedback(FeedbackType::DAMAGE, 0.1f, 4.f, amplitude);
	}
	m_lastHealth = isPlaying ? health : -1;
}

void VRInput::FireFeedback(FeedbackType feedback, float durationInSeconds, float frequency, float amplitude)
{
	// The manifest has one vibration action, bound to both hands: the device argument picks the hand
	auto it = m_actionSets["haptic"].feedbackActions.find("HapticVibration");
	if (it == m_actionSets["haptic"].feedbackActions.end())
		return;

	const char* hand = nullptr;
	switch (feedback)
	{
	case FeedbackType::WHEEL:
	case FeedbackType::RECOIL:
		// The weapon hand, read every time: vr_lefthand_mode can change at any moment
		hand = (CVAR_GET_FLOAT("vr_lefthand_mode") != 0.f) ? "/user/hand/left" : "/user/hand/right";
		break;
	default:
		// Earthquake, train, water splash and damage: both hands
		break;
	}

	vr::VRInputValueHandle_t device = vr::k_ulInvalidInputValueHandle;
	if (hand != nullptr && vr::VRInput()->GetInputSourceHandle(hand, &device) != vr::VRInputError_None)
		return;

	vr::VRInput()->TriggerHapticVibrationAction(it->second, 0.f, durationInSeconds, frequency, amplitude, device);
}

void VRInput::HandleInput(bool isInGame, bool isInMenu)
{
	m_isInGame = isInGame;
	m_isInMenu = isInMenu;

	// Close the wheel outside the game, where the weapon actions aren't polled and it would miss its release event,
	// and when the menu opens
	if (!isInGame || isInMenu)
		VR::WeaponWheel::Close();

	m_vrInputThisFrame = false;
	m_fingerSkeletalData.clear();

	std::vector<vr::VRActiveActionSet_t> activeActionSets;
	std::vector<ActionSet*> actionSets;

	for (auto& [actionSetName, actionSet] : m_actionSets)
	{
		if (isInGame || actionSet.handleWhenNotInGame)
		{
			activeActionSets.push_back(vr::VRActiveActionSet_t{actionSet.handle, vr::k_ulInvalidInputValueHandle, vr::k_ulInvalidActionSetHandle, 0, 0});
			actionSets.push_back(&actionSet);
		}
	}

	const bool updated = !actionSets.empty() && UpdateActionStates(activeActionSets);
	if (!updated)
		VR::WeaponWheel::Close();
	else
	{
		for (auto& actionSet : actionSets)
		{
			for (auto& [actionName, action] : actionSet->actions)
			{
				action.HandleInput(isInGame && !isInMenu);
			}
		}
	}

	if (isInGame && m_vrInputThisFrame)
	{
		ForceWindowToForeground();
	}

	FireFeedbacks();
}

bool VRInput::UpdateActionStates(std::vector<vr::VRActiveActionSet_t>& actionSets)
{
	vr::EVRInputError result = vr::VRInput()->UpdateActionState(actionSets.data(), sizeof(vr::VRActiveActionSet_t), actionSets.size());
	if (result != vr::VRInputError_None)
	{
		gEngfuncs.Con_DPrintf("Error while trying to get active state for input action sets. (Error code: %i)\n", result);
	}
	return result == vr::VRInputError_None;
}

void VRInput::ExecuteCustomAction(const std::string& action)
{
	if (m_customActions.count(action) == 0)
		return;

	if (m_customActions[action].commands.empty())
		return;

	if (m_customActions[action].currentCommand >= m_customActions[action].commands.size())
		m_customActions[action].currentCommand = 0;

	EngineClientCmd(m_customActions[action].commands[m_customActions[action].currentCommand].data());

	m_customActions[action].currentCommand++;
}


void VRInput::SetFingerSkeletalData(vr::ETrackedControllerRole controllerRole, const float fingerCurl[vr::VRFinger_Count], const vr::VRBoneTransform_t* bones, bool hasFingers, bool hasBones)
{
	std::shared_ptr<FingerSkeletalData> data = std::make_shared<FingerSkeletalData>();
	data->hasFingers = hasFingers;
	data->hasBones = hasBones;
	if (hasFingers)
	{
		for (int i = 0; i < vr::VRFinger_Count; i++)
		{
			data->fingerCurl[i] = fingerCurl[i];
		}
	}
	if (hasBones)
	{
		for (int i = 0; i < 31; i++)
		{
			data->bones[i] = bones[i];
		}
	}
	m_fingerSkeletalData[controllerRole] = data;
}

bool VRInput::HasFingerDataForHand(vr::ETrackedControllerRole controllerRole, float fingerCurl[5]) const
{
	{
		auto it = m_fingerSkeletalData.find(controllerRole);
		if (it != m_fingerSkeletalData.end() && it->second && it->second->hasFingers)
		{
			for (int i = 0; i < 5; i++)
			{
				fingerCurl[i] = it->second->fingerCurl[i];
			}
			return true;
		}
	}

	{
		auto it = m_fallbackFingerCurlData.find(controllerRole);
		if (it != m_fallbackFingerCurlData.end())
		{
			for (int i = 0; i < 5; i++)
			{
				fingerCurl[i] = it->second[i];
			}
			return true;
		}
	}

	return false;
}

bool VRInput::HasSkeletalDataForHand(vr::ETrackedControllerRole controllerRole, VRQuaternion* bone_quaternions, Vector* bone_positions) const
{
	auto it = m_fingerSkeletalData.find(controllerRole);
	if (it != m_fingerSkeletalData.end() && it->second && it->second->hasBones)
	{
		const Vector3& vrToHL = gVRRenderer.GetHelper()->GetVRToHL();

		for (int i = 0; i < 31; i++)
		{
			vr::HmdQuaternionf_t& boneQuaternionInVRSpace = it->second->bones[i].orientation;
			bone_quaternions[i] = VRQuaternion{
				boneQuaternionInVRSpace.x * vrToHL.x,
				-boneQuaternionInVRSpace.z * vrToHL.z,
				boneQuaternionInVRSpace.y * vrToHL.y,
				boneQuaternionInVRSpace.w};

			Vector bonePositionInVRSpace = it->second->bones[i].position.v;
			bone_positions[i] = Vector{
				bonePositionInVRSpace.x * vrToHL.x,
				-bonePositionInVRSpace.z * vrToHL.z,
				bonePositionInVRSpace.y * vrToHL.y};
		}
		return true;
	}
	return false;
}

vr::ETrackedControllerRole VRInput::GetRole(vr::VRInputValueHandle_t origin)
{
	vr::InputOriginInfo_t originInfo{0};
	vr::ETrackedControllerRole role = vr::TrackedControllerRole_Invalid;
	if (vr::VRInputError_None == vr::VRInput()->GetOriginTrackedDeviceInfo(origin, &originInfo, sizeof(vr::InputOriginInfo_t)))
	{
		role = vr::VRSystem()->GetControllerRoleForTrackedDeviceIndex(originInfo.trackedDeviceIndex);
	}
	return role;
}

bool VRInput::IsWeapon(vr::ETrackedControllerRole role)
{
	bool leftHandMode = CVAR_GET_FLOAT("vr_lefthand_mode") != 0.f;

	if (leftHandMode && role == vr::TrackedControllerRole_LeftHand)
	{
		return !gVRRenderer.IsHandModel(gHUD.m_leftControllerModelData.controller.modelname) && !gVRRenderer.IsHandSkeletalModel(gHUD.m_leftControllerModelData.controller.modelname);
	}
	else if (!leftHandMode && role == vr::TrackedControllerRole_RightHand)
	{
		return !gVRRenderer.IsHandModel(gHUD.m_rightControllerModelData.controller.modelname) && !gVRRenderer.IsHandSkeletalModel(gHUD.m_rightControllerModelData.controller.modelname);
	}

	return false;
}
