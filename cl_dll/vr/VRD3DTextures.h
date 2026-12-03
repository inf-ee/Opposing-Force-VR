#pragma once

#include "openvr/openvr.h"

// Textures are handed to SteamVR (eye images, menu overlay, skybox) as OpenGL textures. Intel's Windows OpenGL drivers
// can't share them with SteamVR: Submit raises GL_INVALID_OPERATION and the headset stays black, and after one failed
// texture the process's Direct3D 11 devices are removed a few minutes later. So with Intel's driver every texture is handed
// to SteamVR as a Direct3D 11 copy instead (GL_EXT_memory_object_win32), decided before the first one is handed over.
// Launch option -vrtextures gl|d3d overrides the choice.

// Call before handing a texture to SteamVR: in Direct3D mode, turns an OpenGL texture into its Direct3D 11 copy
void VRFixTexture(vr::Texture_t& vrTexture);

void VRFixSkyboxTextures(vr::Texture_t* vrTextures, uint32_t count);

// Call after handing an eye image or the menu overlay to SteamVR
void VRTextureSubmitted();

// Call after vr::VR_Shutdown: releases the Direct3D 11 device and textures
void VRD3DTexturesShutdown();
