// viewer.h: one loaded file, as the parser sees it (cgltf: everything in the file) and as
// raylib loads it (what a game would draw), and the pages of text about it.
#ifndef VIEWER_H
#define VIEWER_H

#include "raylib.h"
#include "gltf.h"
#include "arena.h"

// Everything about one file lives in one arena (cgltf's parse, the decoded image list, the
// names the UI shows): opening the next file clears it in one step, no frees to forget.
// (raylib's Model and textures are raylib's own allocations: UnloadFile hands those back.)
typedef struct LoadedFile
{
	Arena* arena;
	char path[512];
	long bytes;
	double parseMs, loadMs;         // cgltf's parse, raylib's LoadModel
	cgltf_data* gltf;               // NULL if it didn't parse
	cgltf_result parseResult, validateResult;
	Model model;
	bool modelOk;
	ModelAnimation* clips;
	int clipCount;
	Texture2D* images;              // each of the file's images, decoded (0 where it couldn't be)
	int imageCount;
	const char** clipNames;         // for the UI's clip picker
	const char** boneNames;
	BoundingBox bounds;
} LoadedFile;

// The text pages: lines with a tone (and maybe a picture), built once per file. Each page
// has an arena of its own, so its lines are one array that grows in place (nothing else
// pushes in between), and rebuilding it is clearing it.
typedef enum Tone { TONE_TEXT, TONE_HEAD, TONE_DIM, TONE_WARN, TONE_GOOD } Tone;
typedef struct Line { char text[180]; unsigned char tone; short image; } Line;   // image: -1, or one of LoadedFile.images
typedef struct Page { Arena* arena; Line* lines; int count; float scroll; } Page;

typedef enum PageId { PAGE_OVERVIEW, PAGE_NODES, PAGE_MESHES, PAGE_MATERIALS, PAGE_TEXTURES, PAGE_ANIMATION, PAGE_JSON, PAGE_COUNT } PageId;
extern const char* PAGE_NAMES[PAGE_COUNT];


void BuildPages(Page pages[PAGE_COUNT], const LoadedFile* file, int clip);
void BuildAnimationPage(Page* page, const LoadedFile* file, int clip);   // (again when the clip changes)
void FreePage(Page* page);
void ClearPage(Page* page);
Color ToneColor(int tone);   // (main.c)

#endif
