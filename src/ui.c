// ui.c: the immediate mode UI (see ui.h). From slop3d-demos' ui-demo, which explains each
// part at length; this copy keeps its shape and adds scroll regions, list rows and pictures.
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// Draw commands: widgets record, UIDraw replays (so the UI's logic runs where the program's
// update does, and its drawing wherever the program draws)
// ---------------------------------------------------------------------------------------------

static UICmd* Push(UI* ui, UICmdType type)
{
	static UICmd overflow;       // full: drop the command rather than crash
	if (ui->cmdCount >= UI_MAX_COMMANDS) return &overflow;
	UICmd* cmd = &ui->cmds[ui->cmdCount++];
	cmd->type = type;
	cmd->text[0] = 0;
	return cmd;
}

static void PushRect(UI* ui, Rectangle r, Color color)
{
	UICmd* cmd = Push(ui, UI_CMD_RECT);
	cmd->rect = r;
	cmd->color = color;
}

static void PushRectLines(UI* ui, Rectangle r, float thickness, Color color)
{
	UICmd* cmd = Push(ui, UI_CMD_RECT_LINES);
	cmd->rect = r;
	cmd->thickness = thickness;
	cmd->color = color;
}

static void PushText(UI* ui, const char* text, float x, float y, Color color)
{
	UICmd* cmd = Push(ui, UI_CMD_TEXT);
	cmd->rect = (Rectangle){ x, y, 0, ui->style.fontSize };
	cmd->color = color;
	snprintf(cmd->text, sizeof(cmd->text), "%s", text);
}

static float TextWidth(const UI* ui, const char* text)
{
	return MeasureTextEx(ui->style.font, text, ui->style.fontSize, 0).x;
}

void UIDraw(const UI* ui)
{
	for (int i = 0; i < ui->cmdCount; i++)
	{
		const UICmd* cmd = &ui->cmds[i];
		switch (cmd->type)
		{
			case UI_CMD_RECT: DrawRectangleRec(cmd->rect, cmd->color); break;
			case UI_CMD_RECT_LINES: DrawRectangleLinesEx(cmd->rect, cmd->thickness, cmd->color); break;
			case UI_CMD_TEXT: DrawTextEx(ui->style.font, cmd->text, (Vector2){ cmd->rect.x, cmd->rect.y }, cmd->rect.height, 0, cmd->color); break;
			case UI_CMD_TEXTURE:
				DrawTexturePro(cmd->texture, (Rectangle){ 0, 0, (float)cmd->texture.width, (float)cmd->texture.height }, cmd->rect, (Vector2){ 0 }, 0, WHITE);
				break;
			// (raylib's scissor doesn't nest: an inner region is cut to the outer one when recorded)
			case UI_CMD_CLIP: BeginScissorMode((int)cmd->rect.x, (int)cmd->rect.y, (int)cmd->rect.width, (int)cmd->rect.height); break;
			case UI_CMD_UNCLIP:
				EndScissorMode();
				if (cmd->rect.width > 0) BeginScissorMode((int)cmd->rect.x, (int)cmd->rect.y, (int)cmd->rect.width, (int)cmd->rect.height);
				break;
		}
	}
}

// ---------------------------------------------------------------------------------------------
// The frame
// ---------------------------------------------------------------------------------------------

void UIInit(UI* ui, Font font)
{
	memset(ui, 0, sizeof(*ui));
	ui->active = -1;
	ui->focus = -1;
	ui->style = (UIStyle){
		.font = font,
		.rowHeight = 24, .lineHeight = 18, .padding = 10, .fontSize = 16,
		.panel     = (Color){ 24, 25, 32, 235 },
		.text      = (Color){ 225, 225, 230, 255 },
		.dim       = (Color){ 140, 145, 160, 255 },
		.focused   = (Color){ 255, 214, 120, 255 },
		.highlight = (Color){ 255, 200, 80, 255 },
		.track     = (Color){ 0, 0, 0, 120 },
	};
}

void UIBegin(UI* ui, float time)
{
	// All input in one place: the widgets never ask raylib
	Vector2 delta = GetMouseDelta();
	ui->mouse = GetMousePosition();
	ui->wheel = GetMouseWheelMove();
	ui->mousePressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
	ui->mouseDown = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
	ui->mouseReleased = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
	ui->mouseMoved = delta.x != 0 || delta.y != 0;
	bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
	ui->nav = IsKeyPressed(KEY_TAB) ? (shift ? -1 : 1) : 0;
	ui->change = (IsKeyPressed(KEY_LEFT) || IsKeyPressedRepeat(KEY_LEFT)) ? -1 : (IsKeyPressed(KEY_RIGHT) || IsKeyPressedRepeat(KEY_RIGHT)) ? 1 : 0;
	ui->activate = IsKeyPressed(KEY_ENTER);
	if (ui->mouseMoved || ui->mousePressed) ui->mouseStillSince = time;
	// Keyboard focus moves by last frame's count: this frame's widgets haven't run yet
	if (ui->nav && ui->lastWidgetCount > 0)
		ui->focus = ui->focus < 0 ? (ui->nav > 0 ? 0 : ui->lastWidgetCount - 1) : (ui->focus + ui->nav + ui->lastWidgetCount) % ui->lastWidgetCount;
	if (ui->mousePressed) ui->focus = -1;   // (a click elsewhere drops it; a click on a widget takes it)
	ui->widgetCount = 0;
	ui->cmdCount = 0;
	ui->scrollDepth = 0;
	ui->mouseOver = false;
	ui->tooltip[0] = 0;
	ui->time = time;
}

void UIEnd(UI* ui)
{
	if (!ui->mouseDown) ui->active = -1;
	ui->lastWidgetCount = ui->widgetCount;
	if (ui->focus >= ui->widgetCount) ui->focus = -1;
	ui->mouseWasOver = ui->mouseOver || ui->active >= 0;
	if (ui->tooltip[0])
	{
		// Last, so it's over everything
		float pad = 6, w = TextWidth(ui, ui->tooltip) + pad * 2, h = ui->style.fontSize + pad * 2;
		Rectangle box = { ui->mouse.x + 14, ui->mouse.y + 18, w, h };
		box.x = fminf(box.x, GetScreenWidth() - w - 4);
		PushRect(ui, box, (Color){ 14, 15, 20, 245 });
		PushRectLines(ui, box, 1, Fade(ui->style.highlight, 0.6f));
		PushText(ui, ui->tooltip, box.x + pad, box.y + pad, ui->style.text);
	}
}

bool UIWantsMouse(const UI* ui) { return ui->mouseWasOver; }

// ---------------------------------------------------------------------------------------------
// Layout: a cursor that moves down a row per widget
// ---------------------------------------------------------------------------------------------

// Is this rect (partly) visible in the innermost scroll region? Rows that aren't take their
// space and record nothing: a page of 20 000 lines costs only the ones on screen.
static bool Visible(const UI* ui, Rectangle r)
{
	if (ui->scrollDepth == 0) return true;
	Rectangle a = ui->scrolls[ui->scrollDepth - 1].area;
	return r.y + r.height > a.y && r.y < a.y + a.height;
}

// And can the mouse touch it (not under a region's edge)?
static bool Hovered(const UI* ui, Rectangle r)
{
	if (!CheckCollisionPointRec(ui->mouse, r)) return false;
	for (int i = 0; i < ui->scrollDepth; i++) if (!CheckCollisionPointRec(ui->mouse, ui->scrolls[i].area)) return false;
	return true;
}

static Rectangle NextRow(UI* ui, float height)
{
	Rectangle row = { ui->cursor.x, ui->cursor.y, ui->cursor.width, height };
	ui->cursor.y += height;
	ui->lastRect = row;
	return row;
}

void UIBeginPanel(UI* ui, const char* title, float x, float y, float width)
{
	const UIStyle* s = &ui->style;
	ui->panel = (Rectangle){ x, y, width, 0 };
	// Its background goes first (under the widgets) but its height is only known once they've
	// run: reserve the command now, fill it in at the end
	ui->panelCmd = ui->cmdCount;
	Push(ui, UI_CMD_RECT);
	PushText(ui, title, x + s->padding, y + s->padding, s->focused);
	ui->cursor = (Rectangle){ x + s->padding, y + s->padding * 1.5f + s->fontSize, width - 2 * s->padding, 0 };
}

void UIEndPanel(UI* ui)
{
	ui->panel.height = ui->cursor.y - ui->panel.y + ui->style.padding * 0.5f;
	if (ui->panelCmd < ui->cmdCount)
	{
		ui->cmds[ui->panelCmd].rect = ui->panel;
		ui->cmds[ui->panelCmd].color = ui->style.panel;
	}
	if (CheckCollisionPointRec(ui->mouse, ui->panel)) ui->mouseOver = true;
}

void UIBeginArea(UI* ui, Rectangle area)
{
	PushRect(ui, area, ui->style.panel);
	ui->panel = area;
	ui->panelCmd = -1;
	ui->cursor = (Rectangle){ area.x + ui->style.padding, area.y + ui->style.padding, area.width - 2 * ui->style.padding, 0 };
	if (CheckCollisionPointRec(ui->mouse, area)) ui->mouseOver = true;
}

void UIEndArea(UI* ui) { (void)ui; }

void UIBeginScroll(UI* ui, float height, float* scroll)
{
	if (ui->scrollDepth >= UI_MAX_CLIPS) return;
	Rectangle area = { ui->cursor.x, ui->cursor.y, ui->cursor.width, height };
	ui->cursor.y += height;   // (the region's own place in the layout around it)
	UIScroll* s = &ui->scrolls[ui->scrollDepth++];
	*s = (UIScroll){ area, scroll, area.y - *scroll };
	UICmd* cmd = Push(ui, UI_CMD_CLIP);
	cmd->rect = area;
	// Inside, the cursor starts above the area by the scroll, and goes on down
	s->area.width -= 10;   // (room for the bar)
	ui->cursor = (Rectangle){ area.x, s->top, area.width - 12, 0 };
}

void UIEndScroll(UI* ui)
{
	if (ui->scrollDepth == 0) return;
	UIScroll s = ui->scrolls[--ui->scrollDepth];
	s.area.width += 10;
	float content = ui->cursor.y - s.top, view = s.area.height;
	float most = fmaxf(content - view, 0);
	// The wheel scrolls the region under the mouse (the innermost one, since it closes first)
	if (CheckCollisionPointRec(ui->mouse, s.area) && ui->wheel != 0)
	{
		*s.scroll -= ui->wheel * ui->style.lineHeight * 4;
		ui->wheel = 0;
	}
	// The bar: a widget like any other, held while dragged
	int id = ui->widgetCount++;
	Rectangle bar = { s.area.x + s.area.width - 8, s.area.y, 8, view };
	float thumbH = content > view ? fmaxf(view * view / content, 24) : view;
	float thumbY = bar.y + (most > 0 ? (*s.scroll / most) * (view - thumbH) : 0);
	if (CheckCollisionPointRec(ui->mouse, bar) && ui->mousePressed) ui->active = id;
	if (ui->active == id && ui->mouseDown && most > 0) *s.scroll = (ui->mouse.y - bar.y - thumbH * 0.5f) / (view - thumbH) * most;
	*s.scroll = fminf(fmaxf(*s.scroll, 0), most);
	UICmd* cmd = Push(ui, UI_CMD_UNCLIP);
	cmd->rect = ui->scrollDepth > 0 ? ui->scrolls[ui->scrollDepth - 1].area : (Rectangle){ 0 };
	if (content > view)
	{
		PushRect(ui, bar, ui->style.track);
		PushRect(ui, (Rectangle){ bar.x + 1, thumbY, 6, thumbH }, ui->active == id ? ui->style.focused : Fade(ui->style.dim, 0.7f));
	}
	if (CheckCollisionPointRec(ui->mouse, s.area)) ui->mouseOver = true;
	ui->cursor = (Rectangle){ s.area.x, s.area.y + view, s.area.width, 0 };
}

void UIScrollTo(UI* ui, float y, float height)
{
	if (ui->scrollDepth == 0) return;
	UIScroll* s = &ui->scrolls[ui->scrollDepth - 1];
	if (y < *s->scroll) *s->scroll = y;
	if (y + height > *s->scroll + s->area.height) *s->scroll = y + height - s->area.height;
}

// ---------------------------------------------------------------------------------------------
// Interaction: what every widget shares (hovered, focused, held, clicked)
// ---------------------------------------------------------------------------------------------

typedef struct Widget { int id; Rectangle rect; bool visible, hovered, focused, held, clicked; Color color; } Widget;

static Widget BeginWidget(UI* ui, Rectangle rect)
{
	// The id is the call index: stable as long as the same widgets run in the same order
	Widget w = { .id = ui->widgetCount++, .rect = rect };
	w.visible = Visible(ui, rect);
	w.hovered = w.visible && Hovered(ui, rect);
	if (w.hovered && ui->mousePressed && ui->active < 0) { ui->active = w.id; ui->focus = w.id; }
	w.focused = ui->focus == w.id;
	w.held = ui->active == w.id;
	// A click: pressed and released on the same widget (or Enter while it has focus)
	w.clicked = (w.held && ui->mouseReleased && w.hovered) || (w.focused && ui->activate);
	w.color = w.focused ? ui->style.focused : ui->style.text;
	if (w.visible && (w.hovered || w.focused)) PushRect(ui, rect, Fade(ui->style.highlight, w.held ? 0.3f : w.focused ? 0.2f : 0.1f));
	return w;
}

static float TextY(const UI* ui, Rectangle r) { return r.y + (r.height - ui->style.fontSize) * 0.5f; }

static void Label(UI* ui, Widget* w, const char* text) { if (w->visible) PushText(ui, text, w->rect.x + 6, TextY(ui, w->rect), w->color); }

static void Value(UI* ui, Widget* w, const char* text)
{
	if (w->visible) PushText(ui, text, w->rect.x + w->rect.width - 6 - TextWidth(ui, text), TextY(ui, w->rect), w->color);
}

// ---------------------------------------------------------------------------------------------
// Widgets
// ---------------------------------------------------------------------------------------------

bool UIButton(UI* ui, const char* label)
{
	Widget w = BeginWidget(ui, NextRow(ui, ui->style.rowHeight));
	if (w.visible) PushRectLines(ui, w.rect, 1, Fade(w.color, 0.35f));
	Label(ui, &w, label);
	return w.clicked;
}

bool UIToggle(UI* ui, const char* label, bool* value)
{
	Widget w = BeginWidget(ui, NextRow(ui, ui->style.rowHeight));
	bool changed = w.clicked || (w.focused && ui->change);
	if (changed) *value = !*value;
	Label(ui, &w, label);
	if (w.visible)
	{
		Rectangle box = { w.rect.x + w.rect.width - 22, w.rect.y + 5, 14, 14 };
		PushRectLines(ui, box, 1, w.color);
		if (*value) PushRect(ui, (Rectangle){ box.x + 3, box.y + 3, 8, 8 }, w.color);
	}
	return changed;
}

bool UICycle(UI* ui, const char* label, int* index, const char* const* names, int count)
{
	Widget w = BeginWidget(ui, NextRow(ui, ui->style.rowHeight));
	if (count <= 0) { Label(ui, &w, label); Value(ui, &w, "-"); return false; }
	// Click: the next one (the left third of the value: the previous one); Left/Right while focused
	int step = w.focused && ui->change ? ui->change : 0;
	if (w.clicked && !ui->activate) step = ui->mouse.x < w.rect.x + w.rect.width * 0.55f ? -1 : 1;
	else if (w.clicked) step = 1;
	if (step) *index = ((*index + step) % count + count) % count;
	Label(ui, &w, label);
	char text[UI_TEXT_MAX];
	snprintf(text, sizeof(text), "< %s >", names[*index]);
	Value(ui, &w, text);
	return step != 0;
}

bool UISlider(UI* ui, const char* label, float* value, float min, float max, const char* format)
{
	Widget w = BeginWidget(ui, NextRow(ui, ui->style.rowHeight));
	float before = *value;
	Rectangle track = { w.rect.x + w.rect.width * 0.4f, w.rect.y + w.rect.height * 0.5f - 3, w.rect.width * 0.4f, 6 };
	// The drag belongs to the slider it started on, even once the mouse has left it
	if (w.held && ui->mouseDown && max > min)
		*value = min + fminf(fmaxf((ui->mouse.x - track.x) / track.width, 0), 1) * (max - min);
	if (w.focused && ui->change) *value = fminf(fmaxf(*value + ui->change * (max - min) / 50, min), max);
	Label(ui, &w, label);
	if (w.visible)
	{
		float t = max > min ? (*value - min) / (max - min) : 0;
		PushRect(ui, track, ui->style.track);
		PushRect(ui, (Rectangle){ track.x, track.y, track.width * t, track.height }, Fade(w.color, 0.8f));
		PushRect(ui, (Rectangle){ track.x + track.width * t - 3, track.y - 5, 6, 16 }, w.color);
	}
	Value(ui, &w, TextFormat(format, *value));
	return *value != before;
}

// One widget for the whole row: one stop for the keyboard
bool UITabs(UI* ui, int* index, const char* const* names, int count, float tabWidth)
{
	Widget w = BeginWidget(ui, NextRow(ui, ui->style.rowHeight + 4));
	int before = *index;
	if (w.clicked && !ui->activate) { int i = (int)((ui->mouse.x - w.rect.x) / tabWidth); if (i < count) *index = i; }
	else if (w.clicked) *index = (*index + 1) % count;
	if (w.focused && ui->change) *index = ((*index + ui->change) % count + count) % count;
	for (int i = 0; i < count && w.visible; i++)
	{
		Rectangle tab = { w.rect.x + i * tabWidth, w.rect.y, tabWidth - 4, w.rect.height };
		bool selected = i == *index;
		PushRect(ui, tab, selected ? Fade(ui->style.highlight, 0.28f) : ui->style.track);
		PushText(ui, names[i], tab.x + (tab.width - TextWidth(ui, names[i])) * 0.5f, TextY(ui, tab), selected ? w.color : ui->style.dim);
	}
	return *index != before;
}

bool UISelectable(UI* ui, const char* text, bool selected)
{
	Widget w = BeginWidget(ui, NextRow(ui, ui->style.lineHeight + 2));
	if (w.visible && selected) PushRect(ui, w.rect, Fade(ui->style.highlight, 0.3f));
	if (w.visible) PushText(ui, text, w.rect.x + 6, TextY(ui, w.rect), selected || w.focused ? ui->style.focused : ui->style.dim);
	return w.clicked;
}

void UILabel(UI* ui, const char* text, Color color)
{
	Rectangle row = NextRow(ui, ui->style.rowHeight);
	if (Visible(ui, row)) PushText(ui, text, row.x + 6, TextY(ui, row), color);
}

void UIText(UI* ui, const char* text, Color color)
{
	Rectangle row = NextRow(ui, ui->style.lineHeight);
	if (text[0] && Visible(ui, row)) PushText(ui, text, row.x, TextY(ui, row), color);
}

void UIPicture(UI* ui, Texture2D texture, float size, const char* const* lines, int lineCount)
{
	Rectangle row = NextRow(ui, size + 8);
	if (!Visible(ui, row)) return;
	Rectangle box = { row.x, row.y + 4, size, size };
	PushRect(ui, box, ui->style.track);
	if (texture.id)
	{
		// (fit, keeping its shape)
		float k = fminf(size / texture.width, size / texture.height);
		UICmd* cmd = Push(ui, UI_CMD_TEXTURE);
		cmd->texture = texture;
		cmd->rect = (Rectangle){ box.x + (size - texture.width * k) / 2, box.y + (size - texture.height * k) / 2, texture.width * k, texture.height * k };
	}
	for (int i = 0; i < lineCount; i++)
		PushText(ui, lines[i], box.x + size + 12, box.y + 6 + i * ui->style.lineHeight, i == 0 ? ui->style.text : ui->style.dim);
}

void UISpace(UI* ui, float height) { NextRow(ui, height); }

void UITooltip(UI* ui, const char* text)
{
	if (ui->time - ui->mouseStillSince > 0.45f && !ui->mouseDown && Hovered(ui, ui->lastRect))
		snprintf(ui->tooltip, sizeof(ui->tooltip), "%s", text);
}
