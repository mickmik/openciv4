// Checks a mod's own theme: its Resource/Civ4.thm reads the game's from the game's folder, then
// gives one of its styles another skin, drawn with a PNG picture of the mod's (a mod brings no
// TGA). The style it corrects has the mod's picture, premultiplied as a TGA is; the style it
// leaves alone still has the game's.

#include "render/Theme.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace oc4::render;
namespace fs = std::filesystem;

namespace
{
	int failures = 0;

	void check(bool ok, const char* what)
	{
		if (!ok)
		{
			std::printf("FAILED: %s\n", what);
			++failures;
		}
	}

	// A 2 x 2 top-down 32-bit TGA, opaque grey.
	void writeTga(const fs::path& file)
	{
		std::vector<unsigned char> d(18, 0);
		d[2] = 2, d[12] = 2, d[14] = 2, d[16] = 32, d[17] = 0x28;
		for (int i = 0; i < 4; ++i)
			d.insert(d.end(), { 80, 80, 80, 255 });
		std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
	}

	// A 2 x 2 RGBA PNG: (255,0,0,128) (10,20,30,255) / (0,255,0,0) (255,255,255,255).
	void writePng(const fs::path& file)
	{
		static const unsigned char d[] = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00,
			0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d, 0x24, 0x00, 0x00, 0x00, 0x14, 0x49, 0x44,
			0x41, 0x54, 0x78, 0xda, 0x63, 0xf8, 0xcf, 0xc0, 0xd0, 0xc0, 0x25, 0x22, 0x07, 0xa4, 0x40, 0x08, 0x08, 0x00, 0x35, 0xa2, 0x07, 0xb6,
			0x3f, 0x1c, 0x31, 0xe7, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };
		std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(d), std::streamsize(sizeof(d)));
	}

	// The picture's pixel (BGRA) at (x, y) of the bitmap's part.
	const unsigned char* pixel(const Theme::Bitmap& b, int x, int y)
	{
		return &b.picture->bgra[(size_t(int(b.y0) + y) * b.picture->width + size_t(int(b.x0) + x)) * 4];
	}

	std::string panelStyle(const char* name, const char* picture)
	{
		return std::string("with GFC_Control_Panel\n{\n\tstyle SF_CtrlTheme_Civ4_Control_Panel_") + name +
			"_Style\n\t{\n\t\twith GFC_CtrlTheme_Bitmap_Control_Panel_Skin_Inner\n\t\t{\n\t\t\t.Default\n\t\t\t{\n\t\t\t\tlayer {\n"
			"\t\t\t\t\tLayerFlags = GFlags(GCtrlBitmapSkin, GFC_BITMAPSKIN_CENTER_BILINEAR);\n"
			"\t\t\t\t\tDestCombine = GColorCombine(BlendSource,Disable);\n\t\t\t\t\tImage = GBitmap(\"" + picture +
			"\", HVGrid, 1, 1, 0, 0);\n\t\t\t\t\tMargin = GRectMargin(0,0,0,0);\n\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n}\n";
	}
}

int main()
{
	const fs::path dir = fs::current_path() / "theme_mod_test";
	const fs::path mod = dir / "Mods" / "Its";
	fs::remove_all(dir);
	fs::create_directories(dir / "Assets");
	fs::create_directories(dir / "Resource");
	fs::create_directories(mod / "Assets");
	fs::create_directories(mod / "Resource" / "Its");
	writeTga(dir / "Resource/grey.tga");
	std::ofstream(dir / "Resource/Civ4.thm") << panelStyle("Corrected", "grey.tga") << panelStyle("Kept", "grey.tga");
	writePng(mod / "Resource/Its/own.png");
	std::ofstream(mod / "Resource/Civ4.thm") << "include \"../../../Resource/Civ4.thm\";\n" << panelStyle("Corrected", "Its/own.png");

	Theme theme;
	check(theme.load({ mod / "Assets", dir / "Assets" }), "the mod's theme loads");
	for (const std::string& p : theme.problems())
		std::printf("  theme problem: %s\n", p.c_str());
	check(theme.problems().empty(), "no problem reading it");
	check(fs::equivalent(theme.file(), mod), "it is the mod's");

	const Theme::Panel* corrected = theme.panel("Panel_Corrected_Style");
	check(corrected && corrected->inner.size() == 1 && corrected->inner[0].image, "the corrected style has one layer, with a picture");
	if (corrected && corrected->inner.size() == 1 && corrected->inner[0].image)
	{
		const Theme::Bitmap& b = corrected->inner[0].image;
		check(b.picture->width == 2 && b.picture->height == 2, "the PNG's size");
		const unsigned char* half = pixel(b, 0, 0);
		check(half[0] == 0 && half[1] == 0 && half[2] == 128 && half[3] == 128, "half-transparent red, premultiplied");
		const unsigned char* solid = pixel(b, 1, 0);
		check(solid[0] == 30 && solid[1] == 20 && solid[2] == 10 && solid[3] == 255, "an opaque pixel, blue first");
		const unsigned char* clear = pixel(b, 0, 1);
		check(clear[0] == 0 && clear[1] == 0 && clear[2] == 0 && clear[3] == 0, "a transparent pixel is nothing at all");
	}

	const Theme::Panel* kept = theme.panel("Panel_Kept_Style");
	check(kept && kept->inner.size() == 1 && kept->inner[0].image, "the style left alone has the game's layer");
	if (kept && kept->inner.size() == 1 && kept->inner[0].image)
	{
		const unsigned char* p = pixel(kept->inner[0].image, 0, 0);
		check(p[0] == 80 && p[1] == 80 && p[2] == 80 && p[3] == 255, "with the game's picture");
	}

	fs::remove_all(dir);
	if (failures == 0)
		std::printf("theme_mod: all checks passed\n");
	return failures == 0 ? 0 : 1;
}
