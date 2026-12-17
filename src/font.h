// font.h: slop3d's font (m6x11plus by Daniel Linssen, in assets/fonts/) for all the text in
// this program, instead of raylib's built-in one. Same calls as raylib's DrawText / MeasureText
// / DrawFPS, so swapping is a rename.
#ifndef DEMO_FONT_H
#define DEMO_FONT_H

#include "raylib.h"

void LoadDemoFont(void);     // after InitWindow
Font DemoFont(void);
void DrawDemoText(const char* text, int x, int y, int size, Color color);
int MeasureDemoText(const char* text, int size);
void DrawDemoFPS(int x, int y);

#endif
