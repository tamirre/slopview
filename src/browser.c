// browser.c: the folder picker (see browser.h)
#include "browser.h"
#include "viewer.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#if defined(_WIN32)
__declspec(dllimport) unsigned long __stdcall GetLogicalDrives(void);   // (a bit per letter)
#endif

static bool IsSlash(char c) { return c == '/' || c == '\\'; }

// The folder above, or NULL at the top. (On Windows the top is "", the drives.)
static const char* ParentOf(Arena* arena, const char* path)
{
	size_t length = strlen(path);
	if (length == 0 || strcmp(path, "/") == 0) return NULL;
	if (length <= 3 && path[1] == ':') return "";
	while (length > 0 && path[length - 1] != '/') length--;
	if (length > 1 && !(length == 3 && path[1] == ':')) length--;   // (the slash stays in "/" and "C:/")
	return length > 0 ? PushStringCopy(arena, path, length) : NULL;
}

static int CompareEntries(const void* a, const void* b)
{
	const BrowserEntry* x = a;
	const BrowserEntry* y = b;
	if (x->folder != y->folder) return x->folder ? -1 : 1;
	return strcasecmp(x->name, y->name);
}

void BrowserGoTo(Browser* b, const char* path)
{
	if (!b->arena) b->arena = ArenaAlloc(1ull << 30, "browser");
	// (`path` may be in the arena about to be cleared)
	ArenaTemp scratch = GetScratch(&b->arena, 1);
	char* to = PushStringF(scratch.arena, "%s", path);
#if defined(_WIN32)
	for (char* c = to; *c; c++) if (*c == '\\') *c = '/';
#endif
	ArenaClear(b->arena);
	b->path = PushStringF(b->arena, "%s", to);
	ReleaseScratch(scratch);
	b->entries = NULL;
	b->count = b->selected = 0;
	b->scroll = 0;
	b->scrollToSelected = false;

#if defined(_WIN32)
	if (!b->path[0])
	{
		b->entries = PushArray(b->arena, BrowserEntry, 26);
		unsigned long drives = GetLogicalDrives();
		for (int i = 0; i < 26; i++)
			if (drives >> i & 1)
			{
				const char* drive = PushStringF(b->arena, "%c:/", 'A' + i);
				b->entries[b->count++] = (BrowserEntry){ drive, drive, true };
			}
		return;
	}
#endif

	FilePathList all = LoadDirectoryFiles(b->path);
	b->entries = PushArray(b->arena, BrowserEntry, all.count + 1);
	size_t length = strlen(b->path);
	const char* slash = length > 0 && IsSlash(b->path[length - 1]) ? "" : "/";
	for (unsigned i = 0; i < all.count; i++)
	{
		const char* name = GetFileName(all.paths[i]);
		if (name[0] == '.' || name[0] == '$') continue;   // (hidden, and Windows' $Recycle.Bin)
		bool folder = DirectoryExists(all.paths[i]);
		if (!folder && !IsFileExtension(name, ".gltf;.glb")) continue;
		BrowserEntry* e = &b->entries[b->count++];
		e->folder = folder;
		e->path = PushStringF(b->arena, "%s%s%s", b->path, slash, name);
		e->name = PushStringF(b->arena, folder ? "%s/" : "%s", name);
	}
	UnloadDirectoryFiles(all);
	qsort(b->entries, (size_t)b->count, sizeof(BrowserEntry), CompareEntries);
}

static bool Pressed(int key) { return IsKeyPressed(key) || IsKeyPressedRepeat(key); }

const char* BrowserUI(Browser* b, UI* ui, Rectangle area, bool canCancel, bool* cancelled)
{
	const char* picked = NULL;
	const char* go = NULL;
	const char* up = ParentOf(b->arena, b->path);
#if defined(_WIN32)
	const char* home = getenv("USERPROFILE");
#else
	const char* home = getenv("HOME");
#endif

	// Keys: Enter is the widget's that has the focus (Tab), otherwise the selected row's
	if (b->count > 0 && Pressed(KEY_DOWN)) { b->selected = (b->selected + 1) % b->count; b->scrollToSelected = true; }
	if (b->count > 0 && Pressed(KEY_UP)) { b->selected = (b->selected + b->count - 1) % b->count; b->scrollToSelected = true; }
	if (up && Pressed(KEY_BACKSPACE)) go = up;
	int enter = b->count > 0 && ui->focus < 0 && IsKeyPressed(KEY_ENTER) ? b->selected : -1;

	UIBeginArea(ui, area);
	UILabel(ui, "Open a folder of models, or one model", ToneColor(TONE_HEAD));
	// (a long path: its end says more than its start)
	size_t length = strlen(b->path);
	UILabel(ui, !length ? "Drives" : length > 80 ? TextFormat("...%s", b->path + length - 77) : b->path, ToneColor(TONE_TEXT));
	UISpace(ui, 4);
	if (length && UIButton(ui, "open this folder: every .gltf and .glb in it and below")) picked = b->path;
	if (up && UIButton(ui, "up (Backspace)")) go = up;
	if (home && UIButton(ui, "home")) go = home;
	if (canCancel && UIButton(ui, "cancel (O)")) *cancelled = true;
	UISpace(ui, 8);

	UIBeginScroll(ui, area.y + area.height - ui->cursor.y - 34, &b->scroll);
	float top = ui->cursor.y;
	for (int i = 0; i < b->count; i++)
	{
		const BrowserEntry* e = &b->entries[i];
		if (b->scrollToSelected && i == b->selected) UIScrollTo(ui, ui->cursor.y - top, ui->style.lineHeight + 2);
		if (UISelectable(ui, e->name, i == b->selected) || i == enter)
		{
			if (e->folder) go = e->path;
			else picked = e->path;
		}
	}
	if (b->count == 0) UIText(ui, "No folders or models in here", ToneColor(TONE_WARN));
	UIEndScroll(ui);
	b->scrollToSelected = false;
	UILabel(ui, "up/down, Enter   or drop a folder or a model on the window", ToneColor(TONE_DIM));
	UIEndArea(ui);

	if (go && !picked)
	{
		BrowserGoTo(b, go);
		ui->focus = -1;   // (the rows are other rows now)
	}
	return picked;
}
