#include <algorithm>
#include <array>
#include <cmath>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <vector>

#include "hud.h"
#include "cl_util.h"
#include "cl_entity.h"
#include "pm_defs.h"
#include "r_efx.h"
#include "r_studioint.h"

#include "VRScope.h"
#include "VROpenGLInterceptor.h"
#include "VRRenderer.h"
#include "VRHelper.h"
#include "vr_gl.h"

extern engine_studio_api_t IEngineStudio;
void* GetOpenGLFuncAddress(const char* name);
// The game's client weapon code (hl_weapons.cpp): the held weapon's scope is at its high magnification
bool VRScopeHighZoom();

namespace VR::Scope
{

namespace
{
constexpr float NearZ = 0.25f;
constexpr float FarZ = 16384.f;

const auto& Controller()
{
	return (CVAR_GET_FLOAT("vr_lefthand_mode") != 0.f ? gHUD.m_leftControllerModelData : gHUD.m_rightControllerModelData).controller;
}

// Use exactly the rotation passed to StudioSetUpTransform. Tracking-space
// direction vectors include the optional world Z stretch, unlike the model.
struct ControllerPose
{
	Vector position, forward, right, up;

	explicit ControllerPose(VRHelper& helper) : position(helper.GetWeaponPosition())
	{
		AngleVectors(helper.GetWeaponAngles().ToViewAngles(), forward, right, up);
	}

	Vector Local(const Vector& p) const
	{
		const Vector offset = p - position;
		return {DotProduct(offset, forward), DotProduct(offset, right), DotProduct(offset, up)};
	}

	Vector World(const Vector& p) const
	{
		return position + forward * p.x + right * p.y + up * p.z;
	}
};

// The coordinate system used by fxcoef.py. The last attachment selects the
// handedness, so the same model coordinates work on either controller.
struct AttachmentFrame
{
	Vector origin, x, y, z;
	float scale;

	bool Init(const Vector& a, const Vector& b, const Vector& c, const Vector& d)
	{
		origin = a;
		x = b - a;
		const float length = x.Length();
		if (!std::isfinite(length) || length < 0.001f)
			return false;
		x = x / length;
		// vrconvert.py places the first two attachments 8 model units apart.
		scale = length / 8.f;
		y = c - a;
		y = y - x * DotProduct(y, x);
		const float height = y.Length();
		if (!std::isfinite(height) || height < 0.001f)
			return false;
		y = y / height;
		z = CrossProduct(x, y);
		const float side = DotProduct(z, d - a);
		if (side < 0.f)
			z = -z;
		return std::isfinite(side);
	}

	Vector Offset(const Vector& point) const
	{
		return x * point.x + y * point.y + z * point.z;
	}
};

struct Lens
{
	Vector center, forward, right, up;
	float radius;

	bool Init(const AttachmentFrame& frame, const Vector& offset, float modelRadius)
	{
		center = frame.origin + frame.Offset(offset) * frame.scale;
		radius = modelRadius * frame.scale;
		forward = frame.x;
		up = (frame.y * offset.y + frame.z * offset.z).Normalize();
		right = CrossProduct(forward, up);
		return std::isfinite(center.LengthSquared()) && std::isfinite(radius) && radius > 0.f;
	}

	// Test the entire disc against the asymmetric eye frustum. The eye
	// matrices use homogeneous coordinates, so divide by w for metres.
	float Diameter(const Matrix4& view, const Matrix4& projection, float width, float height, bool wasVisible) const
	{
		const Vector4 eye = view * Vector4(center.x, center.y, center.z, 1.f);
		const Vector4 axis = view * Vector4(forward.x, forward.y, forward.z, 0.f);
		const Vector position{eye.x, eye.y, eye.z};
		const Vector direction{axis.x, axis.y, axis.z};
		const float distance = position.Length();
		// A wider exit threshold avoids flickering at the edge of the usable view.
		const float maxDistance = wasVisible ? 0.8f : 0.65f;
		const float minCosine = wasVisible ? 0.7f : 0.8f;
		if (eye.w <= 0.f || distance > eye.w * maxDistance || DotProduct(position, direction) <= distance * direction.Length() * minCosine)
			return 0.f;

		const Vector4 clip = projection * eye;
		const Vector4 u = projection * (view * Vector4(right.x * radius, right.y * radius, right.z * radius, 0.f));
		const Vector4 v = projection * (view * Vector4(up.x * radius, up.y * radius, up.z * radius, 0.f));
		if (clip.w <= 0.f)
			return 0.f;
		for (int i = 0; i < 3; ++i)
		{
			for (float sign : {-1.f, 1.f})
			{
				const float extent = std::hypot(u.w + sign * u[i], v.w + sign * v[i]);
				if (clip.w + sign * clip[i] < -extent)
					return 0.f;
			}
		}

		return (std::max)(width * std::hypot(u.x, v.x), height * std::hypot(u.y, v.y)) / clip.w;
	}
};

bool ParseLens(const char* text, Vector& offset, float& radius)
{
	Vector p;
	float r;
	char extra;
	if (!text || std::sscanf(text, "%f %f %f %f %c", &p.x, &p.y, &p.z, &r, &extra) != 4)
		return false;
	// The transverse offset also defines which way is up.
	if (!std::isfinite(p.LengthSquared()) || !std::isfinite(r * r) || r <= 0.f || p.y * p.y + p.z * p.z < 0.000001f)
		return false;
	offset = p;
	radius = r;
	return true;
}

bool ClearPath(Vector start, Vector end)
{
	const pmtrace_t* trace = gEngfuncs.PM_TraceLine(start, end, PM_TRACELINE_PHYSENTSONLY, 2, -1);
	return trace && !trace->startsolid && !trace->allsolid && trace->fraction == 1.f;
}

bool CameraBlocked(VRHelper& helper, Vector origin, const Vector& forward)
{
	const auto* player = gEngfuncs.GetLocalPlayer();
	if (!player || gEngfuncs.PM_PointContents(origin, nullptr) == CONTENTS_SOLID)
		return true;
	Vector head;
	helper.GetViewOrg(head);
	// A point can already be in empty space beyond a thin brush. Check the
	// player and headset paths, plus geometry clipped by the near plane.
	return !ClearPath(player->curstate.origin, origin) || !ClearPath(head, origin) || !ClearPath(origin, origin + forward * NearZ);
}

Matrix4 Projection(float fov)
{
	const float s = 1.f / std::tan(fov * static_cast<float>(M_PI) / 360.f);
	const float depth = FarZ - NearZ;
	return Matrix4(s, 0, 0, 0, 0, s, 0, 0, 0, 0, -(FarZ + NearZ) / depth, -1, 0, 0, -2.f * NearZ * FarZ / depth, 0);
}

Matrix4 View(const Vector& origin, const Lens& lens)
{
	const Vector& right = lens.right;
	const Vector& up = lens.up;
	const Vector& forward = lens.forward;
	return Matrix4(right.x, up.x, -forward.x, 0.f,
		right.y, up.y, -forward.y, 0.f,
		right.z, up.z, -forward.z, 0.f,
		-DotProduct(right, origin), -DotProduct(up, origin), DotProduct(forward, origin), 1.f);
}

void DrawReticle();

// The optional view owns all its GL resources. It never uses the eye scene
// stack or its fatal error path. Restore the bindings even on a failed setup.
struct ScopeTarget
{
	using DeleteObjects = void(APIENTRY*)(GLsizei, const GLuint*);
	using CheckFramebuffer = GLenum(APIENTRY*)(GLenum);
	DeleteObjects deleteFramebuffers = nullptr;
	DeleteObjects deleteRenderbuffers = nullptr;
	GLuint framebuffer = 0, depth = 0, texture = 0;
	int size = 0, failedSize = 0;
	GLint previousDraw = 0, previousRead = 0;

	void Release()
	{
		if (framebuffer)
			deleteFramebuffers(1, &framebuffer);
		if (depth)
			deleteRenderbuffers(1, &depth);
		if (texture)
			glDeleteTextures(1, &texture);
		*this = {};
	}

	void Allocate(int capacity)
	{
		deleteFramebuffers = reinterpret_cast<DeleteObjects>(GetOpenGLFuncAddress("glDeleteFramebuffers"));
		deleteRenderbuffers = reinterpret_cast<DeleteObjects>(GetOpenGLFuncAddress("glDeleteRenderbuffers"));
		auto check = reinterpret_cast<CheckFramebuffer>(GetOpenGLFuncAddress("glCheckFramebufferStatus"));
		if (!check || !deleteFramebuffers || !deleteRenderbuffers)
			throw OGLErrorException("Missing framebuffer functions");

		constexpr GLenum RenderbufferBinding = 0x8CA7;
		constexpr GLenum FramebufferComplete = 0x8CD5;
		GLint oldTexture, oldDepth;
		TryGLCall(glGetIntegerv, GL_TEXTURE_BINDING_2D, &oldTexture);
		TryGLCall(glGetIntegerv, RenderbufferBinding, &oldDepth);
		glGenTextures(1, &texture);
		glGenFramebuffers(1, &framebuffer);
		glGenRenderbuffers(1, &depth);
		if (!texture || !framebuffer || !depth)
			throw OGLErrorException("Could not allocate framebuffer objects");

		glBindTexture(GL_TEXTURE_2D, texture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, capacity, capacity, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glBindTexture(GL_TEXTURE_2D, oldTexture);
		glBindRenderbuffer(GL_RENDERBUFFER, depth);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, capacity, capacity);
		glBindRenderbuffer(GL_RENDERBUFFER, oldDepth);
		TryGLCall(glBindFramebuffer, GL_FRAMEBUFFER, framebuffer);
		TryGLCall(glFramebufferTexture2D, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
		TryGLCall(glFramebufferRenderbuffer, GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
		if (check(GL_FRAMEBUFFER) != FramebufferComplete)
			throw OGLErrorException("Incomplete framebuffer");
		size = capacity;
	}

	void Restore()
	{
		constexpr GLenum ReadFramebuffer = 0x8CA8;
		glBindFramebuffer(GL_FRAMEBUFFER, previousDraw);
		if (previousRead != previousDraw)
			glBindFramebuffer(ReadFramebuffer, previousRead);
		glPopAttrib();
	}

	bool Begin(int capacity, int resolution, const Matrix4& projection, const Matrix4& view)
	{
		if (capacity == failedSize)
			return false;

		ClearGLErrors();
		bool saved = false, pushedProjection = false, pushedView = false;
		try
		{
			if (capacity != size)
				Release();
			constexpr GLenum ReadFramebufferBinding = 0x8CAA;
			TryGLCall(glGetIntegerv, VRGL_FRAMEBUFFER_BINDING, &previousDraw);
			TryGLCall(glGetIntegerv, ReadFramebufferBinding, &previousRead);
			TryGLCall(glPushAttrib, GL_VIEWPORT_BIT | GL_TRANSFORM_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_SCISSOR_BIT | GL_POLYGON_BIT);
			saved = true;
			if (!framebuffer)
				Allocate(capacity);
			else
				TryGLCall(glBindFramebuffer, GL_FRAMEBUFFER, framebuffer);

			TryGLCall(glViewport, 0, 0, resolution, resolution);
			glEnable(GL_SCISSOR_TEST);
			glScissor(0, 0, resolution, resolution);
			glDepthMask(GL_TRUE);
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			glClearColor(0, 0, 0, 1);
			TryGLCall(glClear, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			glDisable(GL_SCISSOR_TEST);
			glDisable(GL_CULL_FACE);

			TryGLCall(glMatrixMode, GL_PROJECTION);
			TryGLCall(glPushMatrix);
			pushedProjection = true;
			TryGLCall(glLoadMatrixf, projection.get());
			TryGLCall(glMatrixMode, GL_MODELVIEW);
			TryGLCall(glPushMatrix);
			pushedView = true;
			TryGLCall(glLoadMatrixf, view.get());
		}
		catch (const OGLErrorException& e)
		{
			if (pushedView)
				glPopMatrix();
			if (pushedProjection)
			{
				glMatrixMode(GL_PROJECTION);
				glPopMatrix();
			}
			if (saved)
				Restore();
			Release();
			failedSize = capacity;
			gEngfuncs.Con_Printf("VR scope disabled: %s\n", e.what());
			return false;
		}
		HLVR_LockGLMatrices();
		return true;
	}

	void Finish(bool drawReticle)
	{
		HLVR_UnlockGLMatrices();
		if (drawReticle)
			DrawReticle();

		glMatrixMode(GL_MODELVIEW);
		glPopMatrix();
		glMatrixMode(GL_PROJECTION);
		glPopMatrix();
		Restore();
	}
};

struct Model
{
	const char* name;
	Vector lens;
	float radius;
	float fov[2]; // degrees: normal, and high magnification (the secondary attack switches)
};

const Model* CurrentModel()
{
	// Model-space offsets measured in the fxcoef.py attachment frame.
	// Keep the disc just ahead of the rear glass and inside the bevel.
	static const Model models[] = {
		{"models/v_m40a1.mdl", {-25.48f, -1.35f, 1.24f}, 0.77f, {6.f, 2.5f}},
	};
	const auto& controller = Controller();
	for (const auto& model : models)
	{
		if (std::strncmp(controller.modelname, model.name, sizeof(controller.modelname)) == 0)
			return &model;
	}
	return nullptr;
}

// The model attachments are only available after drawing a hand. Store them
// relative to the controller so the next frame uses the latest tracked pose.
struct PoseCache
{
	const Model* model = nullptr;
	bool leftHand = false;
	float scale = 0.f;
	Vector local[4];
};

enum class State
{
	Inactive,
	Blocked,
	Rendering,
	Ready
};

struct FrameView
{
	const Model* model = nullptr;
	State state = State::Inactive;
	Vector origin, forward, lens;
	float radius = 0.f;
	int resolution = 0;
};

ScopeTarget target;
PoseCache poseCache;
FrameView frameView;

struct ParticleState
{
	particle_t* particle;
	Vector org, vel;
	float ramp, die;
	short color, packedColor;
	ptype_t type;
};
std::vector<ParticleState> savedParticles;

// GoldSrc advances native particles and tracers inside R_DrawParticles, once
// per world view. Both SDK allocators prepend to their respective lists. Use
// two already-expired particles to enumerate them without rewriting links.
// The pool is shared. If it is full, skip this auxiliary view.
bool SaveParticles()
{
	auto* effects = gEngfuncs.pEfxAPI;
	if (!effects || !effects->R_AllocParticle || !effects->R_TracerParticles)
		return false;
	Vector zero{};
	particle_t* tracers = effects->R_TracerParticles(zero, zero, -1.f);
	if (!tracers)
		return false;
	tracers->die = -FLT_MAX;
	tracers->deathfunc = nullptr;
	particle_t* particles = effects->R_AllocParticle([](particle_t*, float)
		{
		});
	if (!particles)
		return false;
	particles->die = -FLT_MAX;
	particles->deathfunc = nullptr;

	int frame;
	double now, previous;
	IEngineStudio.GetTimes(&frame, &now, &previous);
	for (particle_t* head : {particles, tracers})
	{
		for (particle_t* p = head->next; p; p = p->next)
		{
			// R_FreeDeadParticles recycles expired nodes before drawing.
			if (p->die < now)
				continue;
			savedParticles.push_back({p, p->org, p->vel, p->ramp, p->die, p->color, p->packedColor, p->type});
			if (p->type == pt_clientcustom)
				p->type = pt_static; // Leave client callbacks to the normal passes.
		}
	}
	return true;
}

constexpr int Segments = 48;
const auto& UnitCircle()
{
	static const auto points = []
	{
		std::array<Vector2D, Segments + 1> result;
		for (int i = 0; i < Segments; ++i)
		{
			const float angle = 2.f * static_cast<float>(M_PI) * i / Segments;
			result[i] = {std::cos(angle), std::sin(angle)};
		}
		result.back() = result.front();
		return result;
	}();
	return points;
}

void DrawLens(const Lens& lens, const ScopeTarget& target, int resolution)
{
	const Vector& center = lens.center;
	const Vector right = lens.right * lens.radius;
	const Vector up = lens.up * lens.radius;
	auto offset = [&](const Vector2D& point)
	{
		return right * point.x + up * point.y;
	};

	glPushAttrib(GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_ENABLE_BIT | GL_POLYGON_BIT | GL_TEXTURE_BIT | GL_COLOR_BUFFER_BIT | GL_LIGHTING_BIT);
	IEngineStudio.GL_SetRenderMode(kRenderNormal);
	glDisable(GL_CULL_FACE);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	// Ignore the second texture unit used for world lightmaps.
	glActiveTexture(GL_TEXTURE0 + 1);
	glDisable(GL_TEXTURE_2D);
	glActiveTexture(GL_TEXTURE0);

	const bool textured = resolution > 0 && target.texture != 0;
	if (textured)
	{
		glEnable(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, target.texture);
		glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
		glColor4f(1.f, 1.f, 1.f, 1.f);
	}
	else
	{
		glDisable(GL_TEXTURE_2D);
		glColor4f(0.f, 0.f, 0.f, 1.f);
	}

	// Sample only the active viewport, inset by half a texel to avoid
	// filtering in stale pixels from the unused part of the target.
	const float mid = textured ? 0.5f * resolution / target.size : 0.f;
	const float span = textured ? 0.5f * (resolution - 1) / target.size : 0.f;
	glBegin(GL_TRIANGLE_FAN);
	glTexCoord2f(mid, mid);
	glVertex3fv(center);
	for (const auto& point : UnitCircle())
	{
		glTexCoord2f(mid + span * point.x, mid + span * point.y);
		glVertex3fv(center + offset(point));
	}
	glEnd();

	glPopAttrib();
}

// The black edge and the crosshair go into the image, so the lens stays one polygon. Drawn on the lens,
// on its plane, they z-fought with it at the edge.
void DrawReticle()
{
	ClearGLErrors();
	glPushAttrib(GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_ENABLE_BIT | GL_POLYGON_BIT | GL_TEXTURE_BIT | GL_COLOR_BUFFER_BIT | GL_LIGHTING_BIT);
	if (glGetError() != GL_NO_ERROR)
		return;

	// Finish pops the scope matrices next. The projection stack may have no further slots.
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();

	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_CULL_FACE);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glActiveTexture(GL_TEXTURE0 + 1);
	glDisable(GL_TEXTURE_2D);
	glActiveTexture(GL_TEXTURE0);
	glDisable(GL_TEXTURE_2D);
	glShadeModel(GL_SMOOTH);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	// The lens shows the circle inscribed in the viewport: fade to black from 75% of its radius,
	// solid black outside it so filtering at the edge finds no scene pixels
	auto ring = [](float inner, float outer, float innerAlpha)
	{
		glBegin(GL_TRIANGLE_STRIP);
		for (const auto& point : UnitCircle())
		{
			glColor4f(0.f, 0.f, 0.f, innerAlpha);
			glVertex2f(point.x * inner, point.y * inner);
			glColor4f(0.f, 0.f, 0.f, 1.f);
			glVertex2f(point.x * outer, point.y * outer);
		}
		glEnd();
	};
	ring(0.75f, 1.f, 0.f);
	ring(1.f, 1.5f, 1.f);

	constexpr float HalfWidth = 0.012f;
	glColor4f(0.f, 0.f, 0.f, 1.f);
	glBegin(GL_QUADS);
	glVertex2f(-1.f, -HalfWidth);
	glVertex2f(1.f, -HalfWidth);
	glVertex2f(1.f, HalfWidth);
	glVertex2f(-1.f, HalfWidth);
	glVertex2f(-HalfWidth, -1.f);
	glVertex2f(HalfWidth, -1.f);
	glVertex2f(HalfWidth, 1.f);
	glVertex2f(-HalfWidth, 1.f);
	glEnd();

	glPopAttrib();
}
}

bool Rendering()
{
	return frameView.state == State::Rendering;
}

void Finish()
{
	if (!Rendering())
		return;

	// Called synchronously by the next CalcRefdef, before the next particle
	// cleanup. Only restore simulation fields, never links or callbacks.
	for (const ParticleState& saved : savedParticles)
	{
		auto& p = *saved.particle;
		p.org = saved.org;
		p.vel = saved.vel;
		p.ramp = saved.ramp;
		p.die = saved.die;
		p.color = saved.color;
		p.packedColor = saved.packedColor;
		p.type = saved.type;
	}
	savedParticles.clear();
	target.Finish(true);
	frameView.state = State::Ready;
}

void Reset()
{
	Finish();
	poseCache = {};
	frameView = {};
	target.Release();
}

bool Begin(VRHelper& helper, VREyeMode eyes, bool playerView)
{
	const bool wasVisible = frameView.state != State::Inactive;
	frameView = {};
	if (CVAR_GET_FLOAT("vr_scope") == 0.f)
	{
		Reset();
		return false;
	}
	const Model* model = playerView && !helper.HasViewEntOverride() && helper.HasValidWeaponController() ? CurrentModel() : nullptr;
	frameView.model = model;
	const bool sameHand = poseCache.leftHand == (CVAR_GET_FLOAT("vr_lefthand_mode") != 0.f);
	const bool havePose = model && model == poseCache.model && sameHand && poseCache.scale == Controller().scale;
	poseCache.model = nullptr; // Only use a pose captured on the preceding frame.
	if (!havePose)
		return false;

	const ControllerPose pose(helper);
	AttachmentFrame frame;
	if (!frame.Init(pose.World(poseCache.local[0]), pose.World(poseCache.local[1]), pose.World(poseCache.local[2]), pose.World(poseCache.local[3])))
		return false;

	frameView.lens = model->lens;
	frameView.radius = model->radius;
	ParseLens(CVAR_GET_STRING("vr_scope_lens"), frameView.lens, frameView.radius);
	Lens lens;
	if (!lens.Init(frame, frameView.lens, frameView.radius))
		return false;

	const Positions& p = helper.GetPositions();
	const bool rightOnly = eyes == VREyeMode::RightOnly || eyes == VREyeMode::RightOnlyMirrored;
	float diameter = 0.f;
	if (!rightOnly)
		diameter = lens.Diameter(p.m_mat4LeftModelView, p.m_mat4LeftProjection, helper.RenderWidth(), helper.RenderHeight(), wasVisible);
	if (rightOnly || eyes == VREyeMode::Both)
		diameter = (std::max)(diameter, lens.Diameter(p.m_mat4RightModelView, p.m_mat4RightProjection, helper.RenderWidth(), helper.RenderHeight(), wasVisible));
	if (!std::isfinite(diameter) || diameter <= 0.f)
		return false;

	frameView.state = State::Blocked;
	if (CameraBlocked(helper, frame.origin, frame.x))
		return false;

	// Allocate the maximum once. A smaller viewport avoids reallocating the
	// texture as the lens moves and limits fill cost to twice its diameter.
	const float requested = CVAR_GET_FLOAT("vr_scope_resolution");
	const int capacity = std::isfinite(requested) ? static_cast<int>(std::clamp(requested, 256.f, 2048.f)) : 1024;
	frameView.resolution = static_cast<int>(std::clamp(std::ceil(diameter / 32.f) * 64.f, 256.f, static_cast<float>(capacity)));
	const float fov = model->fov[VRScopeHighZoom() ? 1 : 0];
	if (!target.Begin(capacity, frameView.resolution, Projection(fov), View(frame.origin, lens)))
		return false;

	if (!SaveParticles())
	{
		target.Finish(false);
		return false;
	}
	frameView.origin = frame.origin;
	frameView.forward = frame.x;
	frameView.state = State::Rendering;
	return true;
}

void ApplyView(float* origin, float* angles)
{
	if (!Rendering())
		return;
	frameView.origin.CopyToArray(origin);
	VectorAngles(frameView.forward, angles);
	angles[0] = -angles[0];
}

void Draw(VRRenderer& renderer)
{
	if (!frameView.model)
		return;

	Vector attachments[4];
	for (int i = 0; i < 4; ++i)
	{
		if (!renderer.GetWeaponControllerAttachment(attachments[i], i))
		{
			poseCache.model = nullptr;
			return;
		}
	}

	if (frameView.state == State::Ready || frameView.state == State::Blocked)
	{
		AttachmentFrame frame;
		Lens lens;
		if (frame.Init(attachments[0], attachments[1], attachments[2], attachments[3]) && lens.Init(frame, frameView.lens, frameView.radius))
			DrawLens(lens, target, frameView.state == State::Ready ? frameView.resolution : 0);
	}

	// Both eyes use the same controller pose. Capture it on the first successful draw.
	if (!poseCache.model)
	{
		VRHelper& helper = *renderer.GetHelper();
		const ControllerPose pose(helper);
		for (int i = 0; i < 4; ++i)
			poseCache.local[i] = pose.Local(attachments[i]);
		poseCache.model = frameView.model;
		poseCache.scale = Controller().scale;
		poseCache.leftHand = CVAR_GET_FLOAT("vr_lefthand_mode") != 0.f;
	}
}
} // namespace VR::Scope
