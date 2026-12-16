#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "hud.h"
#include "cl_util.h"
#include "ammohistory.h"
#include "com_model.h"

#include "VRWeaponWheel.h"
#include "VRRenderer.h"
#include "VRHelper.h"
#include "VRInput.h"
#include "VRTextureHelper.h"
#include "vr_gl.h"

namespace
{
// The wheel is a honeycomb of flat-top hexagons, like in the HL2 VR mod. The empty hand (holster) is in the
// center. Six spokes of weapons go out from it in the directions of 12, 2, 4, 6, 8 and 10 o'clock, with up to three
// cells along each spoke and two more beside the tip.
constexpr int NUM_SPOKES = 6;
constexpr int SPOKE_LENGTH = 5;
constexpr int MAX_CELLS = 1 + NUM_SPOKES * SPOKE_LENGTH;

// Match the WeaponId values in cdll_dll.h. The map can use several classnames
// for the same item, and the base games do not declare the expansion IDs.
struct WheelItem
{
	int id;
	const char* model; // models/v_<model>.mdl
	int idle = 0;
};

constexpr WheelItem Hand{0, "hand"};
constexpr WheelItem Crowbar{1, "crowbar"};
constexpr WheelItem Glock{2, "9mmhandgun"};
constexpr WheelItem Python{3, "357"};
constexpr WheelItem MP5{4, "9mmar"};
constexpr WheelItem Crossbow{6, "crossbow"};
constexpr WheelItem Shotgun{7, "shotgun"};
constexpr WheelItem RPG{8, "rpg"};
constexpr WheelItem Gauss{9, "gauss"};
constexpr WheelItem Egon{10, "egon"};
constexpr WheelItem HornetGun{11, "hgun"};
constexpr WheelItem Grenade{12, "grenade"};
constexpr WheelItem Tripmine{13, "tripmine"};
constexpr WheelItem Satchel{14, "satchel"};
constexpr WheelItem Snark{15, "squeak"};
constexpr WheelItem Grapple{16, "bgrap"};
constexpr WheelItem Eagle{17, "desert_eagle"};
constexpr WheelItem PipeWrench{18, "pipe_wrench"};
constexpr WheelItem M249{19, "saw"};
constexpr WheelItem Displacer{20, "displacer"};
constexpr WheelItem ShockRifle{21, "shock"};
constexpr WheelItem SporeLauncher{22, "spore_launcher"};
constexpr WheelItem SniperRifle{23, "m40a1", 1}; // sequence zero is draw
constexpr WheelItem Knife{24, "knife"};
constexpr WheelItem Penguin{25, "penguin"};

// Each spoke grows from the center, skipping unowned items without leaving gaps.
constexpr WheelItem SPOKES[NUM_SPOKES][SPOKE_LENGTH] = {
	{Glock, Python, Eagle},									// 12 o'clock
	{MP5, Shotgun, Crossbow, SniperRifle},					// 2 o'clock
	{M249, RPG, Gauss, Egon, Displacer},					// 4 o'clock
	{Crowbar, PipeWrench, Knife, Grapple},					// 6 o'clock
	{Snark, Penguin, HornetGun, ShockRifle, SporeLauncher}, // 8 o'clock
	{Grenade, Satchel, Tripmine},							// 10 o'clock
};

// Work in tracking space at 37.5 units per metre, independent of world size and Z stretch.
constexpr float UNITS_PER_METER = 37.5f;
constexpr float WHEEL_SCALE = 1.f;

constexpr float SQRT3 = 1.7320508f;

constexpr float HEX_PITCH = 3.f * WHEEL_SCALE; // distance between the centers of neighbouring hexagons, about 8 cm
constexpr float HEX_GAP = 0.5f * WHEEL_SCALE;  // space between the outlines of neighbours
constexpr float HEX_INRADIUS = HEX_PITCH / 2.f - HEX_GAP / 2.f;
constexpr float HEX_RADIUS = HEX_INRADIUS * 2.f / SQRT3; // corner distance, flat-top hexagon
constexpr float HEX_POINT_RADIUS = HEX_PITCH * 0.55f;	 // how close the hand has to be to a hexagon's center to point at it

constexpr float HEX_EXIT_RADIUS = HEX_PITCH * 0.61f;
constexpr float HOVER_MARGIN = HEX_PITCH * 0.1f;
constexpr float CURSOR_RADIUS = HEX_PITCH * 0.055f;
constexpr int CURSOR_SEGMENTS = 24;

constexpr float WHEEL_DISTANCE = 3.f; // 8 cm in front of the hand
constexpr float QUICK_SWAP_SECONDS = 0.22f;

// The idle cells are lit at the edges. On hover the light moves to the center.
constexpr float TILE_EDGE_ALPHA = 0.24f;
constexpr float HOVER_CENTER_ALPHA = 0.55f;
constexpr float SHADOW_ALPHA = 0.55f;
constexpr float OUTLINE_THICKNESS = 0.1f * WHEEL_SCALE;
constexpr float OUTLINE_HOVER_THICKNESS = 0.15f * WHEEL_SCALE;
constexpr float OUTLINE_ALPHA = 0.75f;
constexpr float OUTLINE_FEATHER = 0.09f * WHEEL_SCALE;
constexpr float HOVER_BRIGHTNESS = 1.4f;
constexpr int TILE_TEXTURE_SIZE = 256;
constexpr float TILE_EXTENT = HEX_RADIUS + 2.f * OUTLINE_FEATHER;

// Fit the visible artwork inside the widest part of the hexagon.
constexpr float ICON_WIDTH = HEX_RADIUS * 1.52f;
constexpr float ICON_HEIGHT = HEX_INRADIUS * 0.8f;
constexpr float ICON_BRIGHTNESS = 0.82f;

// Pixels below this brightness count as empty when looking for the visible part of an icon
constexpr int ICON_VISIBLE_THRESHOLD = 40;

// The HUD sheets have no alpha, their background is dark grey (about 21-29) with scanlines.
// Brightness up to this value is treated as transparent, the rest is scaled to 0..1 alpha.
constexpr int ICON_BACKGROUND_FLOOR = 30;
constexpr int ICON_WHITE_POINT = 190; // keep the fainter outlines legible after downsampling

constexpr float PI = 3.14159265358979f;

// One hexagon of the wheel
struct Cell
{
	float x, y;		// offset from the center of the wheel, in the wheel plane
	WEAPON* weapon; // null for the empty hand in the center
	bool empty;		// the player has the weapon but no ammo for it, it can't be selected
	const WheelItem* item;
};

// No cell is hovered
constexpr int CELL_NONE = -1;

enum class Phase
{
	Closed,
	Opening,
	Open,
	Releasing
};

struct WheelState
{
	Phase phase = Phase::Closed;
	float openedAt = 0.f;
	ControllerModelData preview{};
	bool leftCenter = false; // the hand has been somewhere else than the center since the wheel opened

	// Keep the layout fixed until release, even if the inventory changes.
	float cursorX = 0.f;
	float cursorY = 0.f;
	Cell cells[MAX_CELLS];
	int cellCount = 0;
	int hovered = CELL_NONE;

	// OpenVR tracking space, expressed in HL axes (x, -z, y).
	unsigned int controller = vr::k_unTrackedDeviceIndexInvalid;
	Vector roomCenter;
	Vector roomRight;
	Vector roomUp;

	// The above in the world, refreshed once per frame
	Vector center;
	Vector right;
	Vector up;
};
WheelState g_wheel;

// HL coordinates of the HUD sprites are in the size of the original sprite sheet.
// Keyed by the sprite model name. Weapon sprites are always the 640 sheets, the 320 ones are only used
// when the screen is narrower than 640.
struct SheetInfo
{
	int width;
	int height;
	const char* texture;
};
const std::unordered_map<std::string, SheetInfo> g_sheets = {
	{"sprites/640hud1.spr", {256, 256, "/hud/640hud1.png"}},
	{"sprites/640hud2.spr", {256, 256, "/hud/640hud2.png"}},
	{"sprites/640hud3.spr", {256, 256, "/hud/640hud3.png"}},
	{"sprites/640hud4.spr", {256, 256, "/hud/640hud4.png"}},
	{"sprites/640hud5.spr", {256, 256, "/hud/640hud5.png"}},
	{"sprites/640hud6.spr", {256, 256, "/hud/640hud6.png"}},
	{"sprites/640hud7.spr", {256, 128, "/hud/640hud7.png"}},
	{"sprites/640hud8.spr", {256, 64, "/hud/640hud8.png"}},
	{"sprites/640hud9.spr", {256, 64, "/hud/640hud9.png"}},
};

struct VisibleBounds
{
	float left, right, top, bottom; // in sprite pixels, relative to the sheet
};

// What is kept of a sprite sheet texture. It is read back from the GPU once, when the sheet is first used.
struct SheetData
{
	// Copy of the sheet that is white with alpha from the pixel brightness, so the dark background
	// (with scanlines) doesn't show up as a lighter rectangle. The sprite color is applied when drawing.
	unsigned int maskedTexture = 0;
	std::vector<unsigned char> brightness; // per pixel, to find the visible part of an icon
};

const SheetData& GetSheetData(unsigned int texture, int textureWidth, int textureHeight)
{
	static std::unordered_map<unsigned int, SheetData> cache;

	auto it = cache.find(texture);
	if (it != cache.end())
		return it->second;

	std::vector<unsigned char> pixels(static_cast<size_t>(textureWidth) * textureHeight * 4);
	glBindTexture(GL_TEXTURE_2D, texture);
	glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

	SheetData& data = cache[texture];
	data.brightness.resize(static_cast<size_t>(textureWidth) * textureHeight);
	for (size_t i = 0; i < data.brightness.size(); i++)
	{
		unsigned char* p = &pixels[i * 4];
		const int brightness = (std::max)({p[0], p[1], p[2]});
		const int ink = std::clamp(brightness, ICON_BACKGROUND_FLOOR, ICON_WHITE_POINT) - ICON_BACKGROUND_FLOOR;
		const int alpha = ink * 255 / (ICON_WHITE_POINT - ICON_BACKGROUND_FLOOR);
		data.brightness[i] = static_cast<unsigned char>(brightness);
		p[0] = p[1] = p[2] = 255;
		p[3] = static_cast<unsigned char>(alpha);
	}

	// Opposing Force leaves every other row black on its weapon sheets.
	// Interpolate those gaps before the mipmaps average away half the contrast.
	for (size_t i = textureWidth; i + textureWidth < data.brightness.size(); ++i)
	{
		if (data.brightness[i] == 0 && data.brightness[i - textureWidth] != 0 && data.brightness[i + textureWidth] != 0)
		{
			const int above = pixels[(i - textureWidth) * 4 + 3];
			const int below = pixels[(i + textureWidth) * 4 + 3];
			pixels[i * 4 + 3] = static_cast<unsigned char>((above + below) / 2);
		}
	}

	glGenTextures(1, &data.maskedTexture);
	glBindTexture(GL_TEXTURE_2D, data.maskedTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, textureWidth, textureHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glGenerateMipmap(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, 0);

	return data;
}

// Returns the part of the rect that actually has something drawn, so icons can be centered
// (the weapon sprites are right aligned in their rects)
VisibleBounds GetVisibleBounds(const SheetData& data, int textureWidth, int textureHeight, const SheetInfo& sheet, const Rect& rc)
{
	static std::map<std::tuple<unsigned int, int, int, int, int>, VisibleBounds> cache;

	const auto key = std::make_tuple(data.maskedTexture, rc.left, rc.top, rc.right, rc.bottom);
	auto it = cache.find(key);
	if (it != cache.end())
		return it->second;

	VisibleBounds bounds{static_cast<float>(rc.left), static_cast<float>(rc.right), static_cast<float>(rc.top), static_cast<float>(rc.bottom)};

	const float scaleX = static_cast<float>(textureWidth) / sheet.width;
	const float scaleY = static_cast<float>(textureHeight) / sheet.height;
	int minX = textureWidth, maxX = -1, minY = textureHeight, maxY = -1;
	for (int y = static_cast<int>(rc.top * scaleY); y < static_cast<int>(rc.bottom * scaleY) && y < textureHeight; y++)
	{
		for (int x = static_cast<int>(rc.left * scaleX); x < static_cast<int>(rc.right * scaleX) && x < textureWidth; x++)
		{
			if (data.brightness[static_cast<size_t>(y) * textureWidth + x] > ICON_VISIBLE_THRESHOLD)
			{
				minX = (std::min)(minX, x);
				maxX = (std::max)(maxX, x);
				minY = (std::min)(minY, y);
				maxY = (std::max)(maxY, y);
			}
		}
	}
	if (maxX >= 0)
	{
		bounds = {minX / scaleX, (maxX + 1) / scaleX, minY / scaleY, (maxY + 1) / scaleY};
	}

	cache[key] = bounds;
	return bounds;
}

// Draws a HUD sprite rect as a quad in the wheel plane, centered at the given point
void DrawSprite(HSPRITE sprite, const Rect& rc, const Vector& position, bool hovered, bool empty)
{
	const model_s* model = gEngfuncs.GetSpritePointer(sprite);
	if (model == nullptr)
		return;

	SheetInfo sheet{};
	std::string textureName;
	const auto sheetIt = g_sheets.find(model->name);
	if (sheetIt != g_sheets.end())
	{
		sheet = sheetIt->second;
		textureName = sheet.texture;
	}
	else
	{
		// Sheets not in the table (like the extra ones of Opposing Force): the sprite's own size,
		// "sprites/640hudof01.spr" -> "/hud/640hudof01.png" like the HUD
		const std::string name = model->name;
		if (name.size() <= 12 || name.compare(0, 8, "sprites/") != 0 || name.compare(name.size() - 4, 4, ".spr") != 0)
			return;
		sheet.width = gEngfuncs.pfnSPR_Width(sprite, 0);
		sheet.height = gEngfuncs.pfnSPR_Height(sprite, 0);
		if (sheet.width <= 0 || sheet.height <= 0)
			return;
		textureName = "/hud/" + name.substr(8, name.size() - 12) + ".png";
	}

	unsigned int textureWidth = 0, textureHeight = 0;
	const unsigned int texture = VRTextureHelper::Instance().GetTexture(textureName, textureWidth, textureHeight);
	if (texture == 0)
		return;

	const SheetData& sheetData = GetSheetData(texture, textureWidth, textureHeight);
	const VisibleBounds visible = GetVisibleBounds(sheetData, textureWidth, textureHeight, sheet, rc);

	const float unitsPerPixel = (std::min)(ICON_WIDTH / (visible.right - visible.left), ICON_HEIGHT / (visible.bottom - visible.top));

	// Only sample the artwork. Blank margins can pick up neighbouring sprites
	// at smaller mip levels, especially on the right-aligned HUD sheets.
	const float left = -(visible.right - visible.left) * unitsPerPixel * 0.5f;
	const float right = -left;
	const float top = (visible.bottom - visible.top) * unitsPerPixel * 0.5f;
	const float bottom = -top;

	const float u0 = visible.left / sheet.width + 0.5f / textureWidth;
	const float u1 = visible.right / sheet.width - 0.5f / textureWidth;
	const float v0 = visible.top / sheet.height + 0.5f / textureHeight;
	const float v1 = visible.bottom / sheet.height - 0.5f / textureHeight;

	auto vertex = [&](float u, float v, float x, float y)
	{
		const Vector pos = position + g_wheel.right * x + g_wheel.up * y;
		glTexCoord2f(u, v);
		glVertex3f(pos.x, pos.y, pos.z);
	};

	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, sheetData.maskedTexture);
	if (empty)
		glColor4f(1.f, 0.18f, 0.12f, 1.f);
	else
	{
		const float brightness = hovered ? 1.f : ICON_BRIGHTNESS;
		glColor4f(brightness, brightness, brightness, 1.f);
	}
	glBegin(GL_QUADS);
	vertex(u0, v0, left, top);
	vertex(u1, v0, right, top);
	vertex(u1, v1, right, bottom);
	vertex(u0, v1, left, bottom);
	glEnd();
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}

// The weapon with this id if the player has it
WEAPON* FindWeapon(int id)
{
	WEAPON* weapon = gWR.GetWeapon(id);
	if (weapon->iId == id && gHUD.HasWeapon(id))
		return weapon;

	return nullptr;
}

// The hexagons that are there right now: the empty hand in the center (always first), then the
// weapons the player has, spoke by spoke, including the ones without ammo. Returns how many there are.
int BuildCells(Cell cells[MAX_CELLS])
{
	int count = 0;
	cells[count++] = Cell{0.f, 0.f, nullptr, false, &Hand};

	for (int spoke = 0; spoke < NUM_SPOKES; spoke++)
	{
		// Spoke 0 points up, going clockwise
		const float angle = PI / 2.f - spoke * (PI / 3.f);
		int placed = 0;
		for (const auto& item : SPOKES[spoke])
		{
			if (item.id == 0)
				continue;

			WEAPON* weapon = FindWeapon(item.id);
			if (weapon == nullptr)
				continue;

			// The two neighbours of the tip are half a pitch back and one
			// hexagon row to either side. The first three gestures stay straight.
			++placed;
			const float distance = (placed <= 3 ? placed : 2.5f) * HEX_PITCH;
			const float side = (placed <= 3 ? 0.f : (placed == 4 ? 1.f : -1.f)) * SQRT3 * 0.5f * HEX_PITCH;
			const float x = cosf(angle) * distance + sinf(angle) * side;
			const float y = sinf(angle) * distance - cosf(angle) * side;
			cells[count++] = Cell{x, y, weapon, false, &item};
		}
	}

	return count;
}

Vector GetCellPosition(const Cell& cell)
{
	return g_wheel.center + g_wheel.right * cell.x + g_wheel.up * cell.y;
}

// A disabled cell owns its area too. Moving onto it must not select its neighbour.
int GetHoveredCell(const Cell* cells, int count, float x, float y, int previous)
{
	int nearest = CELL_NONE;
	float closest = HEX_POINT_RADIUS;
	float previousDistance = HEX_EXIT_RADIUS;
	for (int i = 0; i < count; i++)
	{
		const float dx = x - cells[i].x;
		const float dy = y - cells[i].y;
		const float distance = sqrtf(dx * dx + dy * dy);
		if (i == previous)
			previousDistance = distance;
		if (distance < closest)
		{
			closest = distance;
			nearest = i;
		}
	}

	if (nearest != CELL_NONE && cells[nearest].empty)
		return CELL_NONE;

	// Near a shared edge, keep the current cell until the hand clearly crosses it.
	if (previous != CELL_NONE && !cells[previous].empty && previousDistance < HEX_EXIT_RADIUS &&
		(nearest == CELL_NONE || previousDistance < closest + HOVER_MARGIN))
		return previous;
	return nearest;
}

// Preview only the idle pose. Deploying a real item here would change gameplay
// and the previous weapon every time the hand passes through another cell.
void PreviewItem(const WheelItem& item, VRHelper& helper)
{
	auto& model = g_wheel.preview.controller;
	std::snprintf(model.modelname, sizeof(model.modelname), "models/v_%s.mdl", item.model);
	model.sequence = item.idle;

	// Match the controller model scale used by GetWeaponScale on the server.
	const float base = CVAR_GET_FLOAT("vr_weaponscale");
	const std::string scaleName = std::string("vr_") + item.model + "_scale";
	const float scale = CVAR_GET_FLOAT(scaleName.c_str());
	model.scale = (base < 0.01f ? 1.f : base) * (scale < 0.01f ? 1.f : scale) * helper.GetVRToHL().x / UNITS_PER_METER;
}

// Hand motion is measured directly in the room. Map only the displacement from
// the tracked hand to the wheel into the game, so turning, lifts, stair smoothing
// and height corrections move the wheel by exactly the same amount as the hand.
void Refresh(VRHelper& helper, const Vector& hand)
{
	const Vector offset = hand - g_wheel.roomCenter;
	g_wheel.cursorX = DotProduct(offset, g_wheel.roomRight);
	g_wheel.cursorY = DotProduct(offset, g_wheel.roomUp);

	const float yaw = helper.GetWorldYaw() * PI / 180.f;
	const float c = cosf(yaw);
	const float s = sinf(yaw);
	const Vector3 scale = helper.GetVRToHL() * (1.f / UNITS_PER_METER);
	auto toWorld = [&](const Vector& v)
	{
		return Vector{(v.x * c - v.y * s) * scale.x, (v.x * s + v.y * c) * scale.z, v.z * scale.y};
	};
	g_wheel.center = helper.GetWeaponPosition() - toWorld(offset);
	g_wheel.right = toWorld(g_wheel.roomRight);
	g_wheel.up = toWorld(g_wheel.roomUp);

	for (int i = 1; i < g_wheel.cellCount; i++)
	{
		Cell& cell = g_wheel.cells[i];
		cell.empty = cell.weapon->iId != cell.item->id || !gHUD.HasWeapon(cell.item->id) || !gWR.HasAmmo(cell.weapon);
	}

	g_wheel.hovered = GetHoveredCell(g_wheel.cells, g_wheel.cellCount, g_wheel.cursorX, g_wheel.cursorY, g_wheel.hovered);
}

struct Color
{
	float r, g, b;
};

Color GetHudColor()
{
#ifdef RGB_HUD_COLOR
	// Opposing Force uses the current HUD palette, including night vision.
	int r = giR, g = giG, b = giB;
	if (gHUD.isNightVisionOn())
		gHUD.getNightVisionHudItemColor(r, g, b);
#else
	int r, g, b;
	UnpackRGB(r, g, b, RGB_YELLOWISH);
#endif
	return {r / 255.f, g / 255.f, b / 255.f};
}

float SmoothStep(float t)
{
	t = std::clamp(t, 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

// Cache a neutral mask for each state. The HUD color is applied at draw time.
// Premultiplied luminance keeps the dark fill and tinted outline smooth in mipmaps.
unsigned int CreateTileTexture(bool hovered)
{
	const float thickness = hovered ? OUTLINE_HOVER_THICKNESS : OUTLINE_THICKNESS;
	const float outlineAlpha = hovered ? 1.f : OUTLINE_ALPHA;
	std::vector<unsigned char> pixels(TILE_TEXTURE_SIZE * TILE_TEXTURE_SIZE * 2);
	auto coordinate = [](int i)
	{
		return fabsf((2.f * (i + 0.5f) / TILE_TEXTURE_SIZE - 1.f) * TILE_EXTENT);
	};
	for (int y = 0; y < TILE_TEXTURE_SIZE; ++y)
	{
		const float dy = coordinate(y);
		for (int x = 0; x < TILE_TEXTURE_SIZE; ++x)
		{
			const float dx = coordinate(x);
			// Distance to the nearest side controls only the silhouette and border.
			const float inset = HEX_INRADIUS - (std::max)(dy, (SQRT3 * dx + dy) * 0.5f);
			const float coverage = SmoothStep(0.5f + inset / (2.f * OUTLINE_FEATHER));
			const float border = outlineAlpha * SmoothStep(0.5f + (thickness - inset) / (2.f * OUTLINE_FEATHER));

			// Equal radii have the same shade all the way around the center.
			const float radius = SmoothStep(sqrtf(dx * dx + dy * dy) / HEX_INRADIUS);
			const float light = hovered ? 1.f - radius : radius;
			const float tint = (hovered ? HOVER_CENTER_ALPHA : TILE_EDGE_ALPHA) * light;
			const float shadow = SHADOW_ALPHA * (1.f - light);
			const float luminance = border + (1.f - border) * tint;
			const float alpha = luminance + (1.f - border) * shadow;

			const int index = (y * TILE_TEXTURE_SIZE + x) * 2;
			pixels[index] = static_cast<unsigned char>(255.f * coverage * luminance + 0.5f);
			pixels[index + 1] = static_cast<unsigned char>(255.f * coverage * alpha + 0.5f);
		}
	}

	unsigned int texture = 0;
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE8_ALPHA8, TILE_TEXTURE_SIZE, TILE_TEXTURE_SIZE, 0, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, pixels.data());
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glGenerateMipmap(GL_TEXTURE_2D);
	return texture;
}

void DrawTiles(const Color& color)
{
	static const unsigned int idle = CreateTileTexture(false);
	static const unsigned int active = CreateTileTexture(true);
	const Vector right = g_wheel.right * TILE_EXTENT;
	const Vector up = g_wheel.up * TILE_EXTENT;
	auto draw = [&](const Vector& center)
	{
		glTexCoord2f(0.f, 0.f);
		glVertex3fv(center - right - up);
		glTexCoord2f(1.f, 0.f);
		glVertex3fv(center + right - up);
		glTexCoord2f(1.f, 1.f);
		glVertex3fv(center + right + up);
		glTexCoord2f(0.f, 1.f);
		glVertex3fv(center - right + up);
	};

	glEnable(GL_TEXTURE_2D);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glBindTexture(GL_TEXTURE_2D, idle);
	glColor3f(color.r, color.g, color.b);
	glBegin(GL_QUADS);
	for (int i = 0; i < g_wheel.cellCount; ++i)
	{
		if (i != g_wheel.hovered)
			draw(GetCellPosition(g_wheel.cells[i]));
	}
	glEnd();

	if (g_wheel.hovered != CELL_NONE)
	{
		glBindTexture(GL_TEXTURE_2D, active);
		// Keep the HUD hue when one channel is already at full intensity.
		const float peak = (std::max)({color.r, color.g, color.b});
		const float gain = peak * HOVER_BRIGHTNESS > 1.f ? 1.f / peak : HOVER_BRIGHTNESS;
		glColor3f(color.r * gain, color.g * gain, color.b * gain);
		glBegin(GL_QUADS);
		draw(GetCellPosition(g_wheel.cells[g_wheel.hovered]));
		glEnd();
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void SetRenderState()
{
	// The engine may leave any of this on; plain colored geometry needs it all off
	glActiveTexture(GL_TEXTURE0);
	glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	// On Windows the glDisable hook ignores GL_DEPTH_TEST while the VR scene is drawn (VROpenGLInterceptor.cpp),
	// so also make the test always pass and don't write depth. Otherwise the coplanar sprites z-fight with the hexagons.
	glDepthFunc(GL_ALWAYS);
	glDepthMask(GL_FALSE);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_SCISSOR_TEST);
	glEnable(GL_BLEND);
}

void DrawCells()
{
	DrawTiles(GetHudColor());
	for (int i = 0; i < g_wheel.cellCount; i++)
	{
		const Cell& cell = g_wheel.cells[i];
		const Vector center = GetCellPosition(cell);
		const bool hovered = i == g_wheel.hovered;

		// The active HUD sprites include a baked glow. Keep the line art crisp on hover.
		if (const WEAPON* weapon = cell.weapon)
		{
			if (weapon->hInactive != 0)
				DrawSprite(weapon->hInactive, weapon->rcInactive, center, hovered, cell.empty);
			else if (weapon->hActive != 0)
				DrawSprite(weapon->hActive, weapon->rcActive, center, hovered, cell.empty);
		}
	}
}

// Draw a ring at the same projected position used for selection. A dark rim
// keeps it readable over a bright sprite without relying on GL line widths.
void DrawCursor()
{
	const Vector center = g_wheel.center + g_wheel.right * g_wheel.cursorX + g_wheel.up * g_wheel.cursorY;
	auto ring = [&](float inner, float outer)
	{
		glBegin(GL_QUAD_STRIP);
		for (int i = 0; i <= CURSOR_SEGMENTS; i++)
		{
			const float angle = 2.f * PI * i / CURSOR_SEGMENTS;
			const Vector radius = (g_wheel.right * cosf(angle) + g_wheel.up * sinf(angle)) * CURSOR_RADIUS;
			const Vector a = center + radius * inner;
			const Vector b = center + radius * outer;
			glVertex3f(a.x, a.y, a.z);
			glVertex3f(b.x, b.y, b.z);
		}
		glEnd();
	};
	glColor4f(0.f, 0.f, 0.f, 0.7f);
	ring(0.58f, 1.14f);
	glColor4f(1.f, 1.f, 1.f, 1.f);
	ring(0.72f, 1.f);
}

// Same check as CHudAmmo::UserCmd_NextWeapon: no weapon switching while dead or while the game hides the
// weapons (e.g. on a mounted gun, func_tank, which holsters the weapon itself).
// Also not while a camera controls the view (trigger_camera): the wheel isn't drawn then, like the hands.
bool IsWeaponSelectionAllowed(VRHelper& helper)
{
	return !gHUD.m_fPlayerDead && (gHUD.m_iHideHUDDisplay & (HIDEHUD_WEAPONS | HIDEHUD_ALL)) == 0 &&
		   !helper.HasViewEntOverride() && helper.HasValidWeaponController();
}

Vector TrackingColumn(const vr::HmdMatrix34_t& pose, int column)
{
	return {pose.m[0][column], -pose.m[2][column], pose.m[1][column]};
}
} // namespace

namespace VR
{
namespace WeaponWheel
{
void SetButton(bool down)
{
	if (down)
		g_wheel.phase = Phase::Opening;
	else if (g_wheel.phase == Phase::Open)
		g_wheel.phase = Phase::Releasing;
}

bool IsOpen()
{
	return g_wheel.phase == Phase::Open || g_wheel.phase == Phase::Releasing;
}

void Close()
{
	g_wheel.phase = Phase::Closed;
}

Selection Update(unsigned int controller, const Positions& positions)
{
	if (g_wheel.phase == Phase::Closed)
		return {};

	VRHelper* helper = gVRRenderer.GetHelper();
	if (!helper || !IsWeaponSelectionAllowed(*helper) || controller >= vr::k_unMaxTrackedDeviceCount ||
		(g_wheel.phase != Phase::Opening && controller != g_wheel.controller))
	{
		Close();
		return {};
	}

	const bool opening = g_wheel.phase == Phase::Opening;
	const auto& poses = positions.m_rTrackedDevicePose;
	const Vector hand = TrackingColumn(poses[controller].mDeviceToAbsoluteTracking, 3) * UNITS_PER_METER;
	if (opening)
	{
		const auto& hmd = poses[vr::k_unTrackedDeviceIndex_Hmd].mDeviceToAbsoluteTracking;
		g_wheel.roomCenter = hand - TrackingColumn(hmd, 2) * WHEEL_DISTANCE;
		g_wheel.roomRight = TrackingColumn(hmd, 0);
		g_wheel.roomUp = TrackingColumn(hmd, 1);
		g_wheel.controller = controller;
		g_wheel.cellCount = BuildCells(g_wheel.cells);
		g_wheel.hovered = CELL_NONE;
		g_wheel.leftCenter = false;
		g_wheel.openedAt = gEngfuncs.GetClientTime();
		g_wheel.phase = Phase::Open;
	}

	const int previous = g_wheel.hovered;
	Refresh(*helper, hand);
	if (g_wheel.phase == Phase::Releasing)
	{
		Close();
		if (g_wheel.hovered == CELL_NONE)
			return {};
		if (g_wheel.hovered != 0)
			return {Selection::Action::Equip, g_wheel.cells[g_wheel.hovered].weapon};

		const float held = gEngfuncs.GetClientTime() - g_wheel.openedAt;
		const bool tap = !g_wheel.leftCenter && held >= 0.f && held < QUICK_SWAP_SECONDS;
		return {tap ? Selection::Action::QuickSwap : Selection::Action::Holster};
	}

	if (g_wheel.hovered != previous && g_wheel.hovered != CELL_NONE)
	{
		PreviewItem(*g_wheel.cells[g_wheel.hovered].item, *helper);
		if (!opening)
		{
			// PlaySound is a Windows macro in this translation unit.
			gEngfuncs.pfnPlaySoundByName("common/wpn_moveselect.wav", 1);
			g_vrInput.WheelFeedback(false);
		}
	}
	// Any movement off the center counts, including pointing at nothing
	if (g_wheel.hovered != 0)
		g_wheel.leftCenter = true;
	return {};
}

const ControllerModelData* GetPreview()
{
	return IsOpen() && g_wheel.hovered != CELL_NONE ? &g_wheel.preview : nullptr;
}

void Render()
{
	if (g_wheel.phase != Phase::Open)
		return;

	glPushAttrib(GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT | GL_TEXTURE_BIT);
	SetRenderState();

	DrawCells();
	DrawCursor();
	glPopAttrib();
}
} // namespace WeaponWheel
} // namespace VR
