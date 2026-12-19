// browser.h: the folder picker, shown when slopview starts without a path (and by O). Built
// from the same widgets as the rest, so it's the same on Linux and Windows.
#ifndef BROWSER_H
#define BROWSER_H

#include "arena.h"
#include "ui.h"

typedef struct BrowserEntry { const char* name; const char* path; bool folder; } BrowserEntry;

typedef struct Browser
{
	Arena* arena;            // the folder's path and its entries: going to another clears it
	const char* path;        // "" is the list of drives (Windows)
	BrowserEntry* entries;   // folders first, then models
	int count;
	int selected;            // by the up and down keys
	float scroll;
	bool scrollToSelected;
} Browser;

void BrowserGoTo(Browser* b, const char* path);

// One frame of it. Returns the folder or model picked (it lives until the next BrowserGoTo),
// or NULL. canCancel: there's something to go back to; *cancelled says it was asked for.
const char* BrowserUI(Browser* b, UI* ui, Rectangle area, bool canCancel, bool* cancelled);

#endif
