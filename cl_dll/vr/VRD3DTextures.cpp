#include "VRD3DTextures.h"

#include <cstdint>
#include <cstring>

#include "vr_gl.h"

#include "hud.h"
#include "VRInput.h"

#ifdef _WIN32
#include <unordered_map>
#include <d3d11.h>
#include <dxgi1_2.h>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#endif

bool IsValidAddressPointer(void* p);
void* GetOpenGLFuncAddress(const char* name);

namespace
{
#ifdef _WIN32
enum class TextureMode
{
	Undecided,
	OpenGL,
	Direct3D
};
TextureMode textureMode = TextureMode::Undecided;

// GL_EXT_memory_object_win32: OpenGL textures that use the memory of shared Direct3D 11 textures, so OpenGL can draw into them.
// Not WGL_NV_DX_interop: on the Intel Arc 140V some of its copies stay black, and its locks hang once the Direct3D device is removed.
using CreateMemoryObjectsFn = void(APIENTRY*)(GLsizei n, GLuint* memoryObjects);
using DeleteMemoryObjectsFn = void(APIENTRY*)(GLsizei n, const GLuint* memoryObjects);
using MemoryObjectParameterivFn = void(APIENTRY*)(GLuint memoryObject, GLenum pname, const GLint* params);
using ImportMemoryWin32HandleFn = void(APIENTRY*)(GLuint memory, uint64_t size, GLenum handleType, void* handle);
using TexStorageMem2DFn = void(APIENTRY*)(GLenum target, GLsizei levels, GLenum internalFormat, GLsizei width, GLsizei height, GLuint memory, uint64_t offset);
using BlitFramebufferFn = void(APIENTRY*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
using CheckFramebufferStatusFn = GLenum(APIENTRY*)(GLenum target);
constexpr GLenum VRGL_DEDICATED_MEMORY_OBJECT_EXT = 0x9581;
// the Intel driver rejects the D3D11 image handle types
constexpr GLenum VRGL_HANDLE_TYPE_OPAQUE_WIN32_EXT = 0x9587;
constexpr GLenum VRGL_RGBA8 = 0x8058;
constexpr GLenum VRGL_FRAMEBUFFER_COMPLETE = 0x8CD5;
constexpr GLenum VRGL_READ_FRAMEBUFFER = 0x8CA8;
constexpr GLenum VRGL_DRAW_FRAMEBUFFER = 0x8CA9;
constexpr GLenum VRGL_READ_FRAMEBUFFER_BINDING = 0x8CAA;

CreateMemoryObjectsFn vrglCreateMemoryObjectsEXT = nullptr;
DeleteMemoryObjectsFn vrglDeleteMemoryObjectsEXT = nullptr;
MemoryObjectParameterivFn vrglMemoryObjectParameterivEXT = nullptr;
ImportMemoryWin32HandleFn vrglImportMemoryWin32HandleEXT = nullptr;
TexStorageMem2DFn vrglTexStorageMem2DEXT = nullptr;
BlitFramebufferFn vrglBlitFramebuffer = nullptr;
CheckFramebufferStatusFn vrglCheckFramebufferStatus = nullptr;

ID3D11Device* d3dDevice = nullptr;
ID3D11DeviceContext* d3dContext = nullptr;
GLuint readFramebuffer = 0;
GLuint drawFramebuffer = 0;

struct D3DCopy
{
	ID3D11Texture2D* texture = nullptr;
	GLuint memoryObject = 0;
	GLuint glName = 0;
	int width = 0;
	int height = 0;
	bool failed = false;
};
std::unordered_map<GLuint, D3DCopy> d3dCopies;
// Small black texture, handed to SteamVR in place of a texture whose copy failed: never an OpenGL texture once in Direct3D mode
D3DCopy blackTexture;

bool LoadGLFunctions()
{
	vrglCreateMemoryObjectsEXT = reinterpret_cast<CreateMemoryObjectsFn>(GetOpenGLFuncAddress("glCreateMemoryObjectsEXT"));
	vrglDeleteMemoryObjectsEXT = reinterpret_cast<DeleteMemoryObjectsFn>(GetOpenGLFuncAddress("glDeleteMemoryObjectsEXT"));
	vrglMemoryObjectParameterivEXT = reinterpret_cast<MemoryObjectParameterivFn>(GetOpenGLFuncAddress("glMemoryObjectParameterivEXT"));
	vrglImportMemoryWin32HandleEXT = reinterpret_cast<ImportMemoryWin32HandleFn>(GetOpenGLFuncAddress("glImportMemoryWin32HandleEXT"));
	vrglTexStorageMem2DEXT = reinterpret_cast<TexStorageMem2DFn>(GetOpenGLFuncAddress("glTexStorageMem2DEXT"));
	vrglBlitFramebuffer = reinterpret_cast<BlitFramebufferFn>(GetOpenGLFuncAddress("glBlitFramebuffer"));
	vrglCheckFramebufferStatus = reinterpret_cast<CheckFramebufferStatusFn>(GetOpenGLFuncAddress("glCheckFramebufferStatus"));
	for (void* function : {reinterpret_cast<void*>(vrglCreateMemoryObjectsEXT), reinterpret_cast<void*>(vrglDeleteMemoryObjectsEXT),
			 reinterpret_cast<void*>(vrglMemoryObjectParameterivEXT), reinterpret_cast<void*>(vrglImportMemoryWin32HandleEXT),
			 reinterpret_cast<void*>(vrglTexStorageMem2DEXT), reinterpret_cast<void*>(vrglBlitFramebuffer), reinterpret_cast<void*>(vrglCheckFramebufferStatus)})
	{
		if (!IsValidAddressPointer(function))
		{
			gEngfuncs.Con_Printf("GL_EXT_memory_object_win32 not available\n");
			return false;
		}
	}
	return true;
}

// On the adapter SteamVR renders with, so its compositor can open the textures
bool CreateD3DDevice()
{
	int32_t adapterIndex = -1;
	if (vr::VRSystem() != nullptr)
		vr::VRSystem()->GetDXGIOutputInfo(&adapterIndex);
	IDXGIAdapter1* adapter = nullptr;
	IDXGIFactory1* factory = nullptr;
	if (adapterIndex >= 0 && SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))))
	{
		if (FAILED(factory->EnumAdapters1(adapterIndex, &adapter)))
			adapter = nullptr;
		factory->Release();
	}
	HRESULT result = D3D11CreateDevice(adapter, adapter != nullptr ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d3dDevice, nullptr, &d3dContext);
	if (adapter != nullptr)
		adapter->Release();
	if (FAILED(result) || d3dDevice == nullptr)
	{
		gEngfuncs.Con_Printf("Couldn't create a Direct3D 11 device (0x%08lx)\n", result);
		d3dDevice = nullptr;
		d3dContext = nullptr;
		return false;
	}
	return true;
}

void ReleaseD3DCopy(D3DCopy& copy)
{
	if (copy.glName != 0)
		glDeleteTextures(1, &copy.glName);
	if (copy.memoryObject != 0)
		vrglDeleteMemoryObjectsEXT(1, &copy.memoryObject);
	if (copy.texture != nullptr)
		copy.texture->Release();
	copy = D3DCopy{};
}

// A shared Direct3D 11 texture (copy.texture) and an OpenGL texture on its memory (copy.glName)
bool ShareD3DCopy(D3DCopy& copy, int width, int height)
{
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
	HRESULT result = d3dDevice->CreateTexture2D(&desc, nullptr, &copy.texture);
	IDXGIResource1* resource = nullptr;
	if (SUCCEEDED(result))
		result = copy.texture->QueryInterface(__uuidof(IDXGIResource1), reinterpret_cast<void**>(&resource));
	HANDLE handle = nullptr;
	if (SUCCEEDED(result))
	{
		result = resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handle);
		resource->Release();
	}
	if (FAILED(result))
	{
		gEngfuncs.Con_Printf("Couldn't create a shared %dx%d Direct3D 11 texture (0x%08lx)\n", width, height, result);
		ReleaseD3DCopy(copy);
		return false;
	}

	ClearGLErrors();
	vrglCreateMemoryObjectsEXT(1, &copy.memoryObject);
	const GLint dedicated = GL_TRUE;
	vrglMemoryObjectParameterivEXT(copy.memoryObject, VRGL_DEDICATED_MEMORY_OBJECT_EXT, &dedicated);
	vrglImportMemoryWin32HandleEXT(copy.memoryObject, static_cast<uint64_t>(width) * height * 4, VRGL_HANDLE_TYPE_OPAQUE_WIN32_EXT, handle);
	// importing an NT handle doesn't take it over
	CloseHandle(handle);

	GLint previousTexture = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
	glGenTextures(1, &copy.glName);
	glBindTexture(GL_TEXTURE_2D, copy.glName);
	vrglTexStorageMem2DEXT(GL_TEXTURE_2D, 1, VRGL_RGBA8, width, height, copy.memoryObject, 0);
	glBindTexture(GL_TEXTURE_2D, previousTexture);
	const GLenum error = glGetError();
	if (error != GL_NO_ERROR)
	{
		gEngfuncs.Con_Printf("OpenGL couldn't take a shared %dx%d Direct3D 11 texture (GL error %u)\n", width, height, error);
		ReleaseD3DCopy(copy);
		return false;
	}
	copy.width = width;
	copy.height = height;
	return true;
}

// Fills the copy from OpenGL with one colour and reads the first pixel back with Direct3D: does what OpenGL draws reach Direct3D?
bool FillD3DCopy(const D3DCopy& copy, const uint8_t (&rgba)[4])
{
	GLint previousDrawFramebuffer = 0;
	GLfloat previousClearColor[4]{};
	glGetIntegerv(VRGL_FRAMEBUFFER_BINDING, &previousDrawFramebuffer);
	glGetFloatv(GL_COLOR_CLEAR_VALUE, previousClearColor);
	const bool scissor = glIsEnabled(GL_SCISSOR_TEST) != GL_FALSE;
	if (scissor)
		glDisable(GL_SCISSOR_TEST);
	glBindFramebuffer(VRGL_DRAW_FRAMEBUFFER, drawFramebuffer);
	glFramebufferTexture2D(VRGL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, copy.glName, 0);
	const bool complete = vrglCheckFramebufferStatus(VRGL_DRAW_FRAMEBUFFER) == VRGL_FRAMEBUFFER_COMPLETE;
	if (complete)
	{
		glClearColor(rgba[0] / 255.f, rgba[1] / 255.f, rgba[2] / 255.f, rgba[3] / 255.f);
		glClear(GL_COLOR_BUFFER_BIT);
	}
	glFramebufferTexture2D(VRGL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
	glBindFramebuffer(VRGL_DRAW_FRAMEBUFFER, previousDrawFramebuffer);
	glClearColor(previousClearColor[0], previousClearColor[1], previousClearColor[2], previousClearColor[3]);
	if (scissor)
		glEnable(GL_SCISSOR_TEST);
	glFinish();
	if (!complete)
		return false;

	D3D11_TEXTURE2D_DESC desc{};
	copy.texture->GetDesc(&desc);
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	desc.MiscFlags = 0;
	ID3D11Texture2D* staging = nullptr;
	if (FAILED(d3dDevice->CreateTexture2D(&desc, nullptr, &staging)))
		return false;
	d3dContext->CopyResource(staging, copy.texture);
	D3D11_MAPPED_SUBRESOURCE mapped{};
	bool same = false;
	if (SUCCEEDED(d3dContext->Map(staging, 0, D3D11_MAP_READ, 0, &mapped)))
	{
		same = memcmp(mapped.pData, rgba, 4) == 0;
		d3dContext->Unmap(staging, 0);
	}
	staging->Release();
	return same;
}

// Everything the Direct3D mode needs, checked end to end without SteamVR (a failed try with SteamVR is what breaks Intel's driver)
bool InitD3DTextures()
{
	if (!LoadGLFunctions() || !CreateD3DDevice())
		return false;
	glGenFramebuffers(1, &readFramebuffer);
	glGenFramebuffers(1, &drawFramebuffer);
	constexpr uint8_t magenta[4] = {255, 0, 255, 255};
	constexpr uint8_t black[4] = {0, 0, 0, 255};
	if (!ShareD3DCopy(blackTexture, 16, 16))
		return false;
	if (!FillD3DCopy(blackTexture, magenta) || !FillD3DCopy(blackTexture, black))
	{
		gEngfuncs.Con_Printf("What OpenGL draws into a shared Direct3D 11 texture doesn't reach Direct3D\n");
		return false;
	}
	return true;
}

void DecideTextureMode()
{
	textureMode = TextureMode::OpenGL;
	const char* vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
	const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
	const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
	gEngfuncs.Con_Printf("OpenGL: %s, %s, %s\n", vendor != nullptr ? vendor : "?", renderer != nullptr ? renderer : "?", version != nullptr ? version : "?");

	const bool intel = vendor != nullptr && strstr(vendor, "Intel") != nullptr;
	const char* option = nullptr;
	const bool hasOption = gEngfuncs.CheckParm("-vrtextures", &option) != 0 && option != nullptr;
	if (hasOption ? strcmp(option, "d3d") != 0 : !intel)
	{
		gEngfuncs.Con_Printf("VR textures are handed to SteamVR as OpenGL textures%s\n", hasOption ? " (-vrtextures)" : "");
		return;
	}

	if (InitD3DTextures())
	{
		textureMode = TextureMode::Direct3D;
		gEngfuncs.Con_Printf("VR textures are handed to SteamVR as Direct3D 11 textures (%s)\n", hasOption ? "-vrtextures" : "Intel OpenGL driver");
		return;
	}
	gEngfuncs.Con_Printf("Direct3D 11 VR textures aren't possible, VR textures are handed to SteamVR as OpenGL textures\n");
	if (intel && !hasOption)
	{
		g_vrInput.DisplayErrorPopup(
			"Intel's OpenGL driver can't hand images to SteamVR, and the Direct3D 11 workaround doesn't work with this driver either "
			"(see the console for why). The headset will probably stay black. A different graphics driver version may help.");
	}
}

ID3D11Texture2D* CopyToD3D(GLuint glTexture)
{
	GLint previousTexture = 0;
	GLint width = 0;
	GLint height = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
	glBindTexture(GL_TEXTURE_2D, glTexture);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
	glBindTexture(GL_TEXTURE_2D, previousTexture);
	if (width <= 0 || height <= 0)
		return nullptr;

	D3DCopy& copy = d3dCopies[glTexture];
	if (copy.width != width || copy.height != height)
	{
		// copies of GL textures deleted since: CreateGLTexture recreates a resized texture under a new name
		for (auto it = d3dCopies.begin(); it != d3dCopies.end();)
		{
			if (glIsTexture(it->first) == GL_FALSE)
			{
				ReleaseD3DCopy(it->second);
				it = d3dCopies.erase(it);
			}
			else
				++it;
		}
		ReleaseD3DCopy(copy);
		copy.failed = !ShareD3DCopy(copy, width, height);
		// a failed copy is only tried again at another size
		copy.width = width;
		copy.height = height;
		if (copy.failed)
			gEngfuncs.Con_Printf("This %dx%d VR texture is handed to SteamVR as black texture\n", width, height);
	}
	if (copy.failed)
		return nullptr;

	GLint previousReadFramebuffer = 0;
	GLint previousDrawFramebuffer = 0;
	glGetIntegerv(VRGL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
	glGetIntegerv(VRGL_FRAMEBUFFER_BINDING, &previousDrawFramebuffer);
	const bool scissor = glIsEnabled(GL_SCISSOR_TEST) != GL_FALSE;
	if (scissor)
		glDisable(GL_SCISSOR_TEST);

	glBindFramebuffer(VRGL_READ_FRAMEBUFFER, readFramebuffer);
	glFramebufferTexture2D(VRGL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glTexture, 0);
	glBindFramebuffer(VRGL_DRAW_FRAMEBUFFER, drawFramebuffer);
	glFramebufferTexture2D(VRGL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, copy.glName, 0);
	// Flipped: OpenGL's first row is the bottom one, Direct3D's the top one. SteamVR flips OpenGL textures itself.
	vrglBlitFramebuffer(0, 0, width, height, 0, height, width, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	glFramebufferTexture2D(VRGL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
	glFramebufferTexture2D(VRGL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);

	glBindFramebuffer(VRGL_READ_FRAMEBUFFER, previousReadFramebuffer);
	glBindFramebuffer(VRGL_DRAW_FRAMEBUFFER, previousDrawFramebuffer);
	if (scissor)
		glEnable(GL_SCISSOR_TEST);

	// nothing tells Direct3D when OpenGL is done with the copy: wait for it here
	glFinish();
	return copy.texture;
}
#endif
} // namespace

void VRFixTexture(vr::Texture_t& vrTexture)
{
#ifdef _WIN32
	// every texture handed to SteamVR passes here first, so this is decided before the first one
	if (textureMode == TextureMode::Undecided)
		DecideTextureMode();
	if (textureMode != TextureMode::Direct3D || vrTexture.eType != vr::TextureType_OpenGL || vrTexture.handle == nullptr)
		return;
	ID3D11Texture2D* texture = CopyToD3D(static_cast<GLuint>(reinterpret_cast<uintptr_t>(vrTexture.handle)));
	vrTexture.eType = vr::TextureType_DirectX;
	vrTexture.handle = texture != nullptr ? texture : blackTexture.texture;
#endif
}

void VRFixSkyboxTextures(vr::Texture_t* vrTextures, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++)
		VRFixTexture(vrTextures[i]);
}

void VRTextureSubmitted()
{
#ifdef _WIN32
	// SteamVR copies a Direct3D texture with the texture's own device, so its copy only runs once that device is flushed;
	// unflushed, the headset stays black
	if (textureMode == TextureMode::Direct3D)
		d3dContext->Flush();
#endif
}

void VRD3DTexturesShutdown()
{
#ifdef _WIN32
	// The OpenGL side (textures on the shared memory, memory objects, framebuffers) isn't deleted: the engine's OpenGL
	// context may already be gone, and its objects go with it
	for (auto& entry : d3dCopies)
	{
		if (entry.second.texture != nullptr)
			entry.second.texture->Release();
	}
	d3dCopies.clear();
	if (blackTexture.texture != nullptr)
		blackTexture.texture->Release();
	blackTexture = D3DCopy{};
	if (d3dContext != nullptr)
	{
		d3dContext->ClearState();
		d3dContext->Release();
		d3dContext = nullptr;
	}
	if (d3dDevice != nullptr)
	{
		d3dDevice->Release();
		d3dDevice = nullptr;
	}
	// nothing is handed to SteamVR after this; if something is, it isn't set up again
	textureMode = TextureMode::OpenGL;
#endif
}
