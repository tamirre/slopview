// An immediate mode UI, from slop3d-demos' ui-demo (read its README for the ideas), grown
// what a tool needs: scroll regions, selectable list rows, pictures, small text lines.
//
// Every frame the program calls one function per widget. That call lays the widget out,
// reads the input for it, records how to draw it, and returns what happened:
//
//     if (UIButton(ui, "Frame the model")) FrameCamera(view, file);
//     UIToggle(ui, "wireframe", &view->wires);
//
// There's no widget tree to keep in sync with the program: the UI is whatever code ran this
// frame, and the values it changes are the program's own (here: the View struct). The only
// state the UI keeps between frames is a few ids (focus, held).
#ifndef UI_H
#define UI_H

#include "raylib.h"
#include <stdbool.h>

#define UI_MAX_COMMANDS (4096)
#define UI_MAX_WIDGETS  (2048)
#define UI_TEXT_MAX     (180)
#define UI_MAX_CLIPS    (8)

typedef enum UICmdType { UI_CMD_RECT, UI_CMD_RECT_LINES, UI_CMD_TEXT, UI_CMD_TEXTURE, UI_CMD_CLIP, UI_CMD_UNCLIP } UICmdType;

// What to draw, recorded while the widgets run and replayed by UIDraw
typedef struct UICmd
{
	UICmdType type;
	Rectangle rect;              // RECT, RECT_LINES, TEXTURE, CLIP: the box. TEXT: x, y and font size in height.
	float thickness;             // RECT_LINES
	Color color;
	Texture2D texture;           // TEXTURE
	char text[UI_TEXT_MAX];      // TEXT: a copy (the caller's string may not live until the draw)
} UICmd;

typedef struct UIStyle
{
	Font font;
	float rowHeight, lineHeight, padding, fontSize;
	Color panel, text, dim, focused, highlight, track;
} UIStyle;

// A scroll region being built (they nest: a list inside a panel)
typedef struct UIScroll
{
	Rectangle area;              // what's visible
	float* scroll;               // the program's: how far down it's scrolled
	float top;                   // where the content starts (area.y - scroll)
} UIScroll;

typedef struct UI
{
	UIStyle style;

	// Input, read once in UIBegin: widgets only look at these
	Vector2 mouse;
	float wheel;
	bool mousePressed, mouseDown, mouseReleased, mouseMoved;
	int nav;                     // Tab / Shift+Tab: moves the keyboard focus
	int change;                  // Left / Right: changes the focused widget's value
	bool activate;               // Enter: presses the focused widget

	// Kept between frames
	int focus;                   // id of the widget with keyboard focus (-1: none)
	int active;                  // id of the widget the mouse is holding, or -1
	int lastWidgetCount;
	bool mouseWasOver;           // last frame, the mouse was over the UI (UIWantsMouse)
	float mouseStillSince;

	// Rebuilt every frame
	int widgetCount;             // ids are handed out in call order
	bool mouseOver;              // the mouse is over a panel or scroll region this frame
	Rectangle cursor;            // layout: where the next row goes (x, y) and how wide
	Rectangle panel;
	int panelCmd;                // the command reserved for the panel's background
	UIScroll scrolls[UI_MAX_CLIPS];
	int scrollDepth;
	Rectangle lastRect;
	char tooltip[UI_TEXT_MAX];
	UICmd cmds[UI_MAX_COMMANDS];
	int cmdCount;
	float time;
} UI;

void UIInit(UI* ui, Font font);
void UIBegin(UI* ui, float time);
void UIEnd(UI* ui);
void UIDraw(const UI* ui);

// Is the mouse over the UI? Then the 3D view leaves it alone. (Last frame's answer: this
// frame's widgets may not have run yet.)
bool UIWantsMouse(const UI* ui);

// A box of rows at a fixed place. Widgets go one under the other inside it.
void UIBeginPanel(UI* ui, const char* title, float x, float y, float width);
void UIEndPanel(UI* ui);
// A box of a fixed size (the side bars); its rows go where UIBeginPanel's would
void UIBeginArea(UI* ui, Rectangle area);
void UIEndArea(UI* ui);

// Rows between these scroll inside `height` pixels (the wheel, or a drag on the bar), and are
// cut off at its edges. *scroll is the program's.
void UIBeginScroll(UI* ui, float height, float* scroll);
void UIEndScroll(UI* ui);
void UIScrollTo(UI* ui, float y, float height);   // inside a scroll region: bring these rows into sight

// Widgets: each returns true on the frame it was used
bool UIButton(UI* ui, const char* label);
bool UIToggle(UI* ui, const char* label, bool* value);
bool UICycle(UI* ui, const char* label, int* index, const char* const* names, int count);
bool UISlider(UI* ui, const char* label, float* value, float min, float max, const char* format);
bool UITabs(UI* ui, int* index, const char* const* names, int count, float tabWidth);
bool UISelectable(UI* ui, const char* text, bool selected);   // a list row: true when clicked

// Not interactive (no id): a line of text, a picture with lines beside it, empty space
void UILabel(UI* ui, const char* text, Color color);
void UIText(UI* ui, const char* text, Color color);           // a tight line (UIStyle.lineHeight)
void UIPicture(UI* ui, Texture2D texture, float size, const char* const* lines, int lineCount);
void UISpace(UI* ui, float height);

void UITooltip(UI* ui, const char* text);   // right after a widget: shown when the mouse rests on it

#endif
