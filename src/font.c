// font.c: loads the font the way slop3d does (src/text.h there): one big atlas, with mipmaps,
// so text drawn far smaller than the atlas stays smooth instead of shimmering.

#include "font.h"
#include <stddef.h>

#define FONT_PATH "../assets/fonts/m6x11plus.ttf"   // next to bin/
#define FONT_SIZE (144)

static Font s_font;
static bool s_loaded;

void LoadDemoFont(void)
{
	s_font = LoadFontEx(TextFormat("%s" FONT_PATH, GetApplicationDirectory()), FONT_SIZE, NULL, 0);
	if (s_font.texture.id == 0 || s_font.texture.id == GetFontDefault().texture.id) { s_font = GetFontDefault(); return; }   // (missing: raylib's)
	GenTextureMipmaps(&s_font.texture);
	SetTextureFilter(s_font.texture, TEXTURE_FILTER_TRILINEAR);
	s_loaded = true;
}

Font DemoFont(void) { return s_loaded ? s_font : GetFontDefault(); }

// (m6x11 is a pixel font with a small x-height: a size a little larger reads like raylib's)
static float Size(int size) { return size * 1.15f; }

void DrawDemoText(const char* text, int x, int y, int size, Color color)
{
	DrawTextEx(DemoFont(), text, (Vector2){ (float)x, (float)y }, Size(size), Size(size) * 0.025f, color);
}

int MeasureDemoText(const char* text, int size)
{
	return (int)MeasureTextEx(DemoFont(), text, Size(size), Size(size) * 0.025f).x;
}

void DrawDemoFPS(int x, int y)
{
	int fps = GetFPS();
	Color c = fps < 15 ? RED : fps < 30 ? ORANGE : LIME;
	DrawDemoText(TextFormat("%2i FPS", fps), x, y, 20, c);
}
