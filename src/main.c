// slopview: a viewer for glTF / GLB models. Every model under a folder, one at a time: in 3D,
// with views of what's in its vertices, and everything in the file as pages of text.
// See README.md.
//
//   ./run.sh                     asks for a folder or a model (or drop one on the window)
//   ./run.sh path/to/folder      the models under it
//   ./run.sh path/to/file.glb    that one (and the others next to it)
//   ./run.sh file.glb --shot     a picture of each page, then quit
//
// Built like slop3d: memory in arenas by lifetime (the program's, a file's, a page's, a
// frame's), and an immediate mode UI (ui.h).

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "viewer.h"
#include "ui.h"
#include "browser.h"
#include "font.h"
#include "embed.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

EMBED(VIEW_VS, "shaders/view.vs");
EMBED(VIEW_FS, "shaders/view.fs");

#ifndef MAX_MATERIAL_MAPS
#define MAX_MATERIAL_MAPS 12   // (raylib's, from its config.h)
#endif

#define LIST_WIDTH   300
#define INFO_WIDTH   660
#define MAX_BONES    128       // the vertex shader's array
#define PICTURE_SIZE 96

static const char* MODE_NAMES[] = { "lit", "unlit", "normals", "uv checker", "vertex colors", "bone weights" };
#define MODE_COUNT 6

// ---------------------------------------------------------------------------------------------
// The view: its shader and its switches. The UI changes these directly: immediate mode
// keeps no copy of them.
// ---------------------------------------------------------------------------------------------

typedef struct View
{
	Shader shader;
	int locMode, locSkinning, locBone, locColors, locNormals;
	int mode, bone, clip;
	bool wires, skeleton, bounds, normals, grid, paused;
	float clipTime;
	float yaw, pitch, distance;
	Vector3 target;
	RenderTexture2D canvas;   // the 3D view is drawn here, the size of its area
} View;

static Matrix TransformToMatrix(Transform t)
{
	return MatrixMultiply(MatrixMultiply(MatrixScale(t.scale.x, t.scale.y, t.scale.z), QuaternionToMatrix(t.rotation)), MatrixTranslate(t.translation.x, t.translation.y, t.translation.z));
}

// ---------------------------------------------------------------------------------------------
// Loading a file: cgltf for what's in it, raylib for drawing it
// ---------------------------------------------------------------------------------------------

// cgltf asks for memory through these: it all goes into the file's arena, and nothing is
// freed one by one (opening the next file clears the arena)
static void* ArenaAllocForCgltf(void* user, cgltf_size size) { return ArenaPush((Arena*)user, size); }
static void ArenaFreeForCgltf(void* user, void* pointer) { (void)user; (void)pointer; }

static Texture2D DecodeImage(const cgltf_image* image, const char* modelPath)
{
	Image decoded = { 0 };
	const char* ext = image->mime_type && strstr(image->mime_type, "jpeg") ? ".jpg" : ".png";
	if (image->buffer_view)
	{
		const unsigned char* bytes = cgltf_buffer_view_data(image->buffer_view);
		if (bytes) decoded = LoadImageFromMemory(ext, bytes, (int)image->buffer_view->size);
	}
	else if (image->uri && strncmp(image->uri, "data:", 5) == 0)
	{
		const char* comma = strchr(image->uri, ',');
		int size = 0;
		unsigned char* bytes = comma ? DecodeDataBase64((const unsigned char*)(comma + 1), &size) : NULL;
		if (bytes) { decoded = LoadImageFromMemory(strstr(image->uri, "jpeg") ? ".jpg" : ".png", bytes, size); MemFree(bytes); }
	}
	else if (image->uri)
	{
		char uri[512];
		snprintf(uri, sizeof(uri), "%s", image->uri);
		cgltf_decode_uri(uri);   // (%20 and the like)
		decoded = LoadImage(TextFormat("%s/%s", GetDirectoryPath(modelPath), uri));
	}
	if (!decoded.data) return (Texture2D){ 0 };
	Texture2D t = LoadTextureFromImage(decoded);
	UnloadImage(decoded);
	SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
	return t;
}

static void UnloadFile(LoadedFile* f)
{
	if (f->modelOk)
	{
		// UnloadModel leaves the textures (they could be shared): each one once
		for (int i = 0; i < f->model.materialCount; i++)
			for (int k = 0; k < MAX_MATERIAL_MAPS; k++)
			{
				unsigned id = f->model.materials[i].maps[k].texture.id;
				bool seen = id <= 1;
				for (int j = 0; j <= i && !seen; j++)
					for (int m = 0; m < (j == i ? k : MAX_MATERIAL_MAPS) && !seen; m++) seen = f->model.materials[j].maps[m].texture.id == id;
				if (!seen) UnloadTexture(f->model.materials[i].maps[k].texture);
			}
		for (int i = 0; i < f->model.materialCount; i++) f->model.materials[i].shader = (Shader){ rlGetShaderIdDefault(), rlGetShaderLocsDefault() };
		UnloadModel(f->model);
	}
	if (f->clips) UnloadModelAnimations(f->clips, f->clipCount);
	for (int i = 0; i < f->imageCount; i++) if (f->images[i].id) UnloadTexture(f->images[i]);
	Arena* arena = f->arena;
	if (arena) ArenaClear(arena);   // (cgltf's parse, the image list, the name lists: all of it)
	*f = (LoadedFile){ .arena = arena };
}

static void LoadFile(LoadedFile* f, const char* path, Shader shader)
{
	UnloadFile(f);
	if (!f->arena) f->arena = ArenaAlloc(8ull << 30, "file");   // (address space: real memory only as it's used)
	snprintf(f->path, sizeof(f->path), "%s", path);
	f->bytes = GetFileLength(path);

	// Everything in it, as the file has it
	double start = GetTime();
	cgltf_options options = { 0 };
	options.memory.alloc_func = ArenaAllocForCgltf;
	options.memory.free_func = ArenaFreeForCgltf;
	options.memory.user_data = f->arena;
	f->parseResult = cgltf_parse_file(&options, path, &f->gltf);
	if (f->parseResult == cgltf_result_success) f->parseResult = cgltf_load_buffers(&options, f->gltf, path);
	if (f->parseResult != cgltf_result_success) f->gltf = NULL;
	f->parseMs = (GetTime() - start) * 1000.0;
	if (f->gltf)
	{
		f->validateResult = cgltf_validate(f->gltf);
		f->imageCount = (int)f->gltf->images_count;
		f->images = PushArrayZero(f->arena, Texture2D, f->imageCount + 1);
		for (int i = 0; i < f->imageCount; i++) f->images[i] = DecodeImage(&f->gltf->images[i], path);
	}

	// And what raylib makes of it
	start = GetTime();
	f->model = LoadModel(path);
	f->modelOk = f->model.meshCount > 0 && f->model.meshes[0].vaoId != 0;
	if (f->modelOk) f->clips = LoadModelAnimations(path, &f->clipCount);
	f->loadMs = (GetTime() - start) * 1000.0;
	if (!f->modelOk) return;
	for (int i = 0; i < f->model.materialCount; i++) f->model.materials[i].shader = shader;
	f->bounds = GetModelBoundingBox(f->model);
	f->clipNames = PushArray(f->arena, const char*, f->clipCount + 1);
	for (int i = 0; i < f->clipCount; i++) f->clipNames[i] = f->clips[i].name;
	f->boneNames = PushArray(f->arena, const char*, f->model.boneCount + 1);
	for (int i = 0; i < f->model.boneCount; i++) f->boneNames[i] = f->model.bones[i].name;
}

// The whole model in sight: its bounding sphere fits the narrower side of the view
static void FrameCamera(View* v, const LoadedFile* f, float aspect)
{
	float radius = fmaxf(Vector3Distance(f->bounds.min, f->bounds.max) * 0.5f, 0.01f);
	float halfView = tanf(20.0f * DEG2RAD) * fminf(aspect, 1.0f);   // (fovy 40: 20 degrees up and down)
	v->target = Vector3Scale(Vector3Add(f->bounds.min, f->bounds.max), 0.5f);
	v->distance = radius / sinf(atanf(halfView)) * 1.05f;
	v->yaw = 0.6f;
	v->pitch = 0.3f;
}

// ---------------------------------------------------------------------------------------------
// Drawing the model
// ---------------------------------------------------------------------------------------------

static float ClipLength(const LoadedFile* f, int clip)
{
	return clip >= 0 && clip < f->clipCount ? f->clips[clip].frameCount / 60.0f : 0.0f;   // (raylib samples glTF clips 60 times a second)
}

// The pose the clip has now (model space, a Transform per bone), or NULL: the bind pose
static Transform* CurrentPose(const View* v, const LoadedFile* f)
{
	if (v->clip < 0 || v->clip >= f->clipCount || f->model.boneCount == 0) return NULL;
	const ModelAnimation* a = &f->clips[v->clip];
	if (a->frameCount <= 0 || a->boneCount != f->model.boneCount) return NULL;
	int frame = (int)(v->clipTime * 60.0f);
	return a->framePoses[frame < a->frameCount ? frame : a->frameCount - 1];
}

static void DrawFile(View* v, const LoadedFile* f, Arena* frame)
{
	const Model* model = &f->model;
	Transform* pose = CurrentPose(v, f);
	bool canSkin = pose && model->boneCount <= MAX_BONES;
	// One matrix per bone, from where it was in the bind pose to where the clip has it (this
	// frame's only: the frame arena)
	Matrix* skin = PushArray(frame, Matrix, model->boneCount + 1);
	if (canSkin)
		for (int b = 0; b < model->boneCount; b++)
			skin[b] = MatrixMultiply(MatrixInvert(TransformToMatrix(model->bindPose[b])), TransformToMatrix(pose[b]));

	SetShaderValue(v->shader, v->locBone, &v->bone, SHADER_UNIFORM_INT);
	for (int pass = 0; pass < (v->wires ? 2 : 1); pass++)
	{
		int mode = pass == 1 ? 6 : v->mode;   // (6: the wireframe's flat green)
		SetShaderValue(v->shader, v->locMode, &mode, SHADER_UNIFORM_INT);
		if (pass == 1) rlEnableWireMode();
		rlDisableBackfaceCulling();   // (both sides, single-sided or not)
		for (int i = 0; i < model->meshCount; i++)
		{
			Mesh mesh = model->meshes[i];
			int skinning = canSkin && mesh.boneIds && mesh.boneWeights ? 1 : 0;
			int colors = mesh.colors ? 1 : 0, normals = mesh.normals ? 1 : 0;
			SetShaderValue(v->shader, v->locSkinning, &skinning, SHADER_UNIFORM_INT);
			SetShaderValue(v->shader, v->locColors, &colors, SHADER_UNIFORM_INT);
			SetShaderValue(v->shader, v->locNormals, &normals, SHADER_UNIFORM_INT);
			if (skinning)
			{
				// (raylib uploads a mesh's own boneMatrices when it has them; else these)
				if (mesh.boneMatrices) memcpy(mesh.boneMatrices, skin, sizeof(Matrix) * model->boneCount);
				rlEnableShader(v->shader.id);
				rlSetUniformMatrices(v->shader.locs[SHADER_LOC_BONE_MATRICES], skin, model->boneCount);
			}
			DrawMesh(mesh, model->materials[model->meshMaterial ? model->meshMaterial[i] : 0], model->transform);
		}
		rlEnableBackfaceCulling();
		if (pass == 1) rlDisableWireMode();
	}

	float scale = fmaxf(Vector3Distance(f->bounds.min, f->bounds.max), 0.01f);
	if (v->bounds) DrawBoundingBox(f->bounds, YELLOW);
	if (v->normals)
	{
		// Each vertex's normal as stored (the bind pose: they don't follow a clip)
		float length = scale * 0.02f;
		for (int i = 0; i < model->meshCount; i++)
		{
			const Mesh* m = &model->meshes[i];
			if (!m->normals) continue;
			int step = m->vertexCount > 20000 ? m->vertexCount / 20000 : 1;
			for (int k = 0; k < m->vertexCount; k += step)
			{
				Vector3 p = { m->vertices[k * 3], m->vertices[k * 3 + 1], m->vertices[k * 3 + 2] };
				Vector3 n = { m->normals[k * 3], m->normals[k * 3 + 1], m->normals[k * 3 + 2] };
				DrawLine3D(p, Vector3Add(p, Vector3Scale(n, length)), (Color){ 90, 200, 255, 255 });
			}
		}
	}
	if (v->skeleton && model->boneCount > 0)
	{
		// The bones, over everything: a line from each to its parent
		rlDrawRenderBatchActive();
		rlDisableDepthTest();
		for (int b = 0; b < model->boneCount; b++)
		{
			Vector3 at = pose ? pose[b].translation : model->bindPose[b].translation;
			int parent = model->bones[b].parent;
			Color c = b == v->bone ? (Color){ 255, 80, 60, 255 } : (Color){ 255, 220, 120, 255 };
			if (parent >= 0) DrawLine3D(at, pose ? pose[parent].translation : model->bindPose[parent].translation, c);
			DrawSphere(at, scale * (b == v->bone ? 0.008f : 0.004f), c);
		}
		rlDrawRenderBatchActive();
		rlEnableDepthTest();
	}
}

static void DrawView(View* v, const LoadedFile* f, Rectangle area, Arena* frame)
{
	int w = (int)area.width, h = (int)area.height;
	if (v->canvas.texture.width != w || v->canvas.texture.height != h)
	{
		if (v->canvas.id) UnloadRenderTexture(v->canvas);
		v->canvas = LoadRenderTexture(w, h);
	}
	Camera3D camera = { .target = v->target, .up = { 0, 1, 0 }, .fovy = 40, .projection = CAMERA_PERSPECTIVE };
	camera.position = Vector3Add(v->target, (Vector3){ v->distance * cosf(v->pitch) * sinf(v->yaw), v->distance * sinf(v->pitch), v->distance * cosf(v->pitch) * cosf(v->yaw) });
	BeginTextureMode(v->canvas);
	ClearBackground((Color){ 34, 36, 44, 255 });
	rlSetClipPlanes(v->distance * 0.005, v->distance * 200.0);   // (a 2 cm gem and a 50 m tower both fit)
	BeginMode3D(camera);
	if (v->grid)
	{
		// In powers of ten: about ten lines across the model, under its feet
		float size = fmaxf(Vector3Distance(f->bounds.min, f->bounds.max), 0.01f);
		float spacing = powf(10.0f, floorf(log10f(size)));
		if (size / spacing < 4) spacing *= 0.5f;
		rlPushMatrix();
		rlTranslatef(0, f->bounds.min.y, 0);
		DrawGrid(24, spacing);
		rlPopMatrix();
	}
	if (f->modelOk) DrawFile(v, f, frame);
	EndMode3D();
	EndTextureMode();
}

// ---------------------------------------------------------------------------------------------
// The UI
// ---------------------------------------------------------------------------------------------

Color ToneColor(int tone)
{
	switch (tone)
	{
		case TONE_HEAD: return (Color){ 240, 200, 110, 255 };
		case TONE_DIM: return (Color){ 140, 145, 160, 255 };
		case TONE_WARN: return (Color){ 240, 110, 90, 255 };
		case TONE_GOOD: return (Color){ 130, 220, 150, 255 };
		default: return (Color){ 225, 225, 230, 255 };
	}
}

// A page: its lines as UI rows in a scroll region (only the ones in sight record anything)
static void PageUI(UI* ui, Page* page, const LoadedFile* f, float height)
{
	UIBeginScroll(ui, height, &page->scroll);
	for (int i = 0; i < page->count; i++)
	{
		const Line* l = &page->lines[i];
		if (l->image < 0) { UIText(ui, l->text, ToneColor(l->tone)); continue; }
		// A picture, and three lines beside it ("name|where|type size")
		char text[sizeof(l->text)];
		snprintf(text, sizeof(text), "%s", l->text);
		const char* parts[3] = { text, "", "" };
		for (int k = 1; k < 3; k++)
		{
			char* bar = strchr(parts[k - 1], '|');
			if (!bar) break;
			*bar = 0;
			parts[k] = bar + 1;
		}
		UIPicture(ui, l->image < f->imageCount ? f->images[l->image] : (Texture2D){ 0 }, PICTURE_SIZE, parts, 3);
	}
	UIEndScroll(ui);
}

// ---------------------------------------------------------------------------------------------
// The list of models: every .gltf and .glb under a folder (or next to a file). Its own arena:
// opening another folder clears it.
// ---------------------------------------------------------------------------------------------

typedef struct ModelList
{
	Arena* arena;
	FilePathList files;     // raylib's (UnloadDirectoryFiles)
	const char** names;     // each as the list shows it: under the folder
	char* root;
	int current;
} ModelList;

static void OpenPath(ModelList* list, const char* path)
{
	if (!list->arena) list->arena = ArenaAlloc(1ull << 30, "list");
	if (list->files.paths) UnloadDirectoryFiles(list->files);
	ArenaClear(list->arena);
	bool single = FileExists(path) && !DirectoryExists(path);
	list->root = PushStringF(list->arena, "%s", single ? GetDirectoryPath(path) : path);
	list->files = DirectoryExists(list->root) ? LoadDirectoryFilesEx(list->root, ".gltf;.glb", !single) : (FilePathList){ 0 };
	// Sorted (an insertion sort: a few hundred names)
	for (unsigned i = 1; i < list->files.count; i++)
		for (unsigned j = i; j > 0 && strcmp(list->files.paths[j - 1], list->files.paths[j]) > 0; j--)
		{
			char* t = list->files.paths[j];
			list->files.paths[j] = list->files.paths[j - 1];
			list->files.paths[j - 1] = t;
		}
	list->names = PushArray(list->arena, const char*, list->files.count + 1);
	size_t rootLength = strlen(list->root);
	for (unsigned i = 0; i < list->files.count; i++)
	{
		const char* name = list->files.paths[i] + (strncmp(list->files.paths[i], list->root, rootLength) == 0 ? rootLength : 0);
		while (*name == '/' || *name == '\\') name++;
		list->names[i] = PushStringF(list->arena, "%s", name);
	}
	list->current = list->files.count > 0 ? 0 : -1;
	for (unsigned i = 0; single && i < list->files.count; i++) if (strcmp(GetFileName(list->files.paths[i]), GetFileName(path)) == 0) list->current = (int)i;
}

static const char* MemoryText(Arena* a) { return a ? TextFormat("%s %.1f MB (peak %.1f)", a->name, a->pos / 1048576.0, a->peak / 1048576.0) : ""; }

// ---------------------------------------------------------------------------------------------

int main(int argc, char** argv)
{
	bool shot = false, check = false;
	const char* start = NULL;
	for (int i = 1; i < argc; i++)
	{
		if (strcmp(argv[i], "--shot") == 0) shot = true;
		else if (strcmp(argv[i], "--check") == 0) check = true;
		else start = argv[i];
	}
	bool browsing = !start && !shot && !check;   // no path: ask for one
	if (!start) start = ".";
	SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT);
	InitWindow(1680, 940, "slopview");
	SetWindowMinSize(1280, 640);
	LoadDemoFont();
	SetTargetFPS(60);

	// Memory, by how long it lives: the program's (this arena), a file's (LoadedFile.arena),
	// a page's (Page.arena), a frame's (cleared at the top of every frame)
	Arena* program = ArenaAlloc(1ull << 30, "program");
	Arena* frame = ArenaAlloc(1ull << 30, "frame");

	// The models: the folder given, or the one picked in the browser (which starts in the
	// current one). Another can be dropped on the window.
	static ModelList list;
	static Browser browser;
	if (browsing) BrowserGoTo(&browser, GetWorkingDirectory());
	else OpenPath(&list, start);
	FilePathList files = list.files;
	const char** names = list.names;

	View v = { .grid = true };
	v.shader = LoadShaderFromMemory((const char*)VIEW_VS, (const char*)VIEW_FS);
	v.locMode = GetShaderLocation(v.shader, "mode");
	v.locSkinning = GetShaderLocation(v.shader, "skinning");
	v.locBone = GetShaderLocation(v.shader, "bone");
	v.locColors = GetShaderLocation(v.shader, "hasColors");
	v.locNormals = GetShaderLocation(v.shader, "hasNormals");

	// --check: every file loaded and every page built, a line about each, then quit
	if (check)
	{
		if (files.count == 0) { printf("No .gltf or .glb files under %s\n", list.root); CloseWindow(); return 1; }
		static LoadedFile f;
		static Page checkPages[PAGE_COUNT];
		int bad = 0;
		for (unsigned i = 0; i < files.count; i++)
		{
			LoadFile(&f, files.paths[i], v.shader);
			BuildPages(checkPages, &f, f.clipCount > 0 ? 0 : -1);
			bool ok = f.gltf && f.validateResult == cgltf_result_success && f.modelOk;
			bad += !ok;
			printf("%s  %-48s parse %6.1f ms, raylib %6.1f ms, file arena %6.2f MB%s%s\n", ok ? "ok  " : "FAIL", names[i], f.parseMs, f.loadMs,
				f.arena->pos / 1048576.0, f.gltf ? "" : "  (didn't parse)", f.modelOk ? "" : "  (raylib couldn't load it)");
		}
		printf("%d files, %d with problems\n", files.count, bad);
		UnloadFile(&f);
		CloseWindow();
		return bad ? 1 : 0;
	}

	static UI ui;   // (big: its command buffer)
	UIInit(&ui, DemoFont());
	static LoadedFile file;
	static Page pages[PAGE_COUNT];
	int page = PAGE_OVERVIEW, loaded = -1, shotStep = 0, shotFrames = 0;
	int current = browsing ? -1 : list.current;
	float listScroll = 0;
	bool scrollListToCurrent = true;

	while (!WindowShouldClose())
	{
		ArenaClear(frame);
		float W = (float)GetScreenWidth(), H = (float)GetScreenHeight();
		// A folder or a model dropped on the window, or picked in the browser: the list
		// becomes that
		const char* opened = NULL;
		if (IsFileDropped())
		{
			FilePathList dropped = LoadDroppedFiles();
			if (dropped.count > 0) opened = PushStringF(frame, "%s", dropped.paths[0]);
			UnloadDroppedFiles(dropped);
		}
		bool wasBrowsing = browsing;
		if (browsing && !opened)
		{
			bool canCancel = list.root != NULL, cancelled = canCancel && IsKeyPressed(KEY_O);
			float width = fminf(W - 80, 800);
			UIBegin(&ui, (float)GetTime());
			opened = BrowserUI(&browser, &ui, (Rectangle){ (W - width) / 2, 40, width, H - 80 }, canCancel, &cancelled);
			UIEnd(&ui);
			if (cancelled) browsing = false;
		}
		if (opened)
		{
			OpenPath(&list, opened);
			files = list.files;
			names = list.names;
			current = list.current;
			loaded = -1;
			listScroll = 0;
			scrollListToCurrent = true;
			browsing = false;
			UnloadFile(&file);
			for (int p = 0; p < PAGE_COUNT; p++) ClearPage(&pages[p]);
		}
		if (wasBrowsing)   // (the frame it closes in too: the keys that closed it stay its own)
		{
			BeginDrawing();
			ClearBackground((Color){ 22, 23, 28, 255 });
			UIDraw(&ui);
			EndDrawing();
			if (!browsing) ui.focus = -1;
			continue;
		}
		Rectangle viewArea = { LIST_WIDTH, 0, W - LIST_WIDTH - INFO_WIDTH, H };

		// --shot: a picture of each page (the skeleton showing), then one in the uv view
		if (shot)
		{
			page = shotStep < PAGE_COUNT ? shotStep : PAGE_OVERVIEW;
			v.skeleton = true;
			v.mode = shotStep == PAGE_COUNT ? 3 : 0;
		}

		// Keys (the UI's own are Tab, Enter, Left and Right: they move and use its focus)
		int before = current;
		if (files.count > 0 && (IsKeyPressed(KEY_DOWN) || IsKeyPressedRepeat(KEY_DOWN))) current = (current + 1) % (int)files.count;
		if (files.count > 0 && (IsKeyPressed(KEY_UP) || IsKeyPressedRepeat(KEY_UP))) current = (current + (int)files.count - 1) % (int)files.count;
		if (current != before) scrollListToCurrent = true;
		for (int p = 0; p < PAGE_COUNT; p++) if (IsKeyPressed(KEY_ONE + p)) page = p;
		if (IsKeyPressed(KEY_V)) v.mode = (v.mode + 1) % MODE_COUNT;
		if (IsKeyPressed(KEY_X)) v.wires = !v.wires;
		if (IsKeyPressed(KEY_K)) v.skeleton = !v.skeleton;
		if (IsKeyPressed(KEY_B)) v.bounds = !v.bounds;
		if (IsKeyPressed(KEY_N)) v.normals = !v.normals;
		if (IsKeyPressed(KEY_G)) v.grid = !v.grid;
		if (IsKeyPressed(KEY_F)) FrameCamera(&v, &file, viewArea.width / viewArea.height);
		if (IsKeyPressed(KEY_SPACE)) v.paused = !v.paused;
		if (file.clipCount > 0 && IsKeyPressed(KEY_PERIOD)) { v.clip = (v.clip + 1) % file.clipCount; v.clipTime = 0; }
		if (file.clipCount > 0 && IsKeyPressed(KEY_COMMA)) { v.clip = (v.clip + file.clipCount - 1) % file.clipCount; v.clipTime = 0; }
		if (file.model.boneCount > 0 && (IsKeyPressed(KEY_RIGHT_BRACKET) || IsKeyPressedRepeat(KEY_RIGHT_BRACKET))) v.bone = (v.bone + 1) % file.model.boneCount;
		if (file.model.boneCount > 0 && (IsKeyPressed(KEY_LEFT_BRACKET) || IsKeyPressedRepeat(KEY_LEFT_BRACKET))) v.bone = (v.bone + file.model.boneCount - 1) % file.model.boneCount;
		Page* shown = &pages[page];
		if (IsKeyPressed(KEY_PAGE_DOWN)) shown->scroll += H * 0.8f;
		if (IsKeyPressed(KEY_PAGE_UP)) shown->scroll -= H * 0.8f;
		if (IsKeyPressed(KEY_HOME)) shown->scroll = 0;
		if (IsKeyPressed(KEY_END)) shown->scroll = 1e9f;   // (the scroll region clamps it)

		// ---- The UI: one call per widget, and the values they change are ours -----------------
		int clipBefore = v.clip;
		UIBegin(&ui, (float)GetTime());

		// The file list
		UIBeginArea(&ui, (Rectangle){ 0, 0, LIST_WIDTH, H });
		UILabel(&ui, TextFormat("%d models  (up / down)", files.count), ToneColor(TONE_HEAD));
		bool browse = UIButton(&ui, "open another (O)") || IsKeyPressed(KEY_O);
		UIBeginScroll(&ui, H - ui.cursor.y - 10, &listScroll);
		float rowTop = ui.cursor.y;
		for (unsigned i = 0; i < files.count; i++)
		{
			if (scrollListToCurrent && (int)i == current) UIScrollTo(&ui, ui.cursor.y - rowTop, ui.style.lineHeight + 2);
			if (UISelectable(&ui, names[i], (int)i == current)) current = (int)i;
		}
		UIEndScroll(&ui);
		UIEndArea(&ui);
		scrollListToCurrent = false;

		// The pages
		UIBeginArea(&ui, (Rectangle){ W - INFO_WIDTH, 0, INFO_WIDTH, H });
		UITabs(&ui, &page, PAGE_NAMES, PAGE_COUNT, (INFO_WIDTH - 20) / (float)PAGE_COUNT);
		UISpace(&ui, 6);
		PageUI(&ui, &pages[page], &file, H - ui.cursor.y - 10);
		UIEndArea(&ui);

		// The view's switches, over the view
		UIBeginPanel(&ui, "View", viewArea.x + 12, 96, 330);
		UICycle(&ui, "show", &v.mode, MODE_NAMES, MODE_COUNT);
		UITooltip(&ui, "V: what the surface shows (lit, its normals, its uvs...)");
		UIToggle(&ui, "wireframe (X)", &v.wires);
		UIToggle(&ui, "skeleton (K)", &v.skeleton);
		UIToggle(&ui, "normals (N)", &v.normals);
		UIToggle(&ui, "bounding box (B)", &v.bounds);
		UIToggle(&ui, "grid (G)", &v.grid);
		if (file.clipCount > 0)
		{
			UICycle(&ui, "clip (, .)", &v.clip, file.clipNames, file.clipCount);
			UISlider(&ui, "time", &v.clipTime, 0, ClipLength(&file, v.clip), "%.2f s");
			UIToggle(&ui, "paused (space)", &v.paused);
		}
		if (file.model.boneCount > 0)
		{
			UICycle(&ui, "bone ([ ])", &v.bone, file.boneNames, file.model.boneCount);
			UITooltip(&ui, "red in the skeleton; its weights in the 'bone weights' view");
		}
		if (UIButton(&ui, "frame the model (F)")) FrameCamera(&v, &file, viewArea.width / viewArea.height);
		UIEndPanel(&ui);
		UIEnd(&ui);
		if (v.clip != clipBefore) { v.clipTime = 0; BuildAnimationPage(&pages[PAGE_ANIMATION], &file, v.clip); }

		// A new file: chosen by the keys or the list
		if (current >= 0 && current != loaded)
		{
			LoadFile(&file, files.paths[current], v.shader);
			loaded = current;
			v.clip = file.clipCount > 0 ? 0 : -1;
			for (int c = 0; c < file.clipCount && getenv("SLOPVIEW_CLIP"); c++) if (strcmp(file.clipNames[c], getenv("SLOPVIEW_CLIP")) == 0) v.clip = c;   // (for --shot)
			v.clipTime = 0;
			v.bone = 0;
			FrameCamera(&v, &file, viewArea.width / viewArea.height);
			BuildPages(pages, &file, v.clip);
		}

		// The clip plays on (round and round)
		float length = ClipLength(&file, v.clip);
		if (!v.paused && length > 0) v.clipTime = fmodf(v.clipTime + (shot ? 0.4f : GetFrameTime()), length);

		// Orbit, when the mouse is on the view and not on the UI: drag turns, right-drag
		// slides, the wheel comes closer
		Vector2 mouse = GetMousePosition(), drag = GetMouseDelta();
		if (CheckCollisionPointRec(mouse, viewArea) && !UIWantsMouse(&ui) && Vector2Length(drag) < 150)
		{
			if (IsMouseButtonDown(MOUSE_BUTTON_LEFT))
			{
				v.yaw -= drag.x * 0.006f;
				v.pitch = Clamp(v.pitch + drag.y * 0.006f, -1.5f, 1.5f);
			}
			if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT))
			{
				Vector3 right = { cosf(v.yaw), 0, -sinf(v.yaw) };
				float k = v.distance * 0.0015f;
				v.target = Vector3Add(v.target, Vector3Add(Vector3Scale(right, -drag.x * k), (Vector3){ 0, drag.y * k, 0 }));
			}
			v.distance *= powf(0.88f, GetMouseWheelMove());
		}

		if (browse && !shot)
		{
			BrowserGoTo(&browser, DirectoryExists(list.root) ? list.root : GetWorkingDirectory());
			browsing = true;
			ui.focus = -1;
		}

		// ---- Drawing -------------------------------------------------------------------------
		DrawView(&v, &file, viewArea, frame);
		BeginDrawing();
		ClearBackground((Color){ 22, 23, 28, 255 });
		DrawTextureRec(v.canvas.texture, (Rectangle){ 0, 0, viewArea.width, -viewArea.height }, (Vector2){ viewArea.x, viewArea.y }, WHITE);
		int x = (int)viewArea.x + 14, vertices = 0, triangles = 0;
		for (int i = 0; i < file.model.meshCount; i++) { vertices += file.model.meshes[i].vertexCount; triangles += file.model.meshes[i].triangleCount; }
		DrawDemoText(GetFileName(file.path), x, 12, 24, WHITE);
		DrawDemoText(TextFormat("%d vertices, %d triangles, %d meshes, %d materials, %d bones, %d clips", vertices, triangles,
			file.model.meshCount, file.model.materialCount, file.model.boneCount, file.clipCount), x, 42, 16, ToneColor(TONE_DIM));
		if (files.count == 0)
		{
			// Nothing to show: say how to get something
			int cy = (int)H / 2 - 60;
			DrawDemoText(TextFormat("No .gltf or .glb models under %s", list.root), x, cy, 24, ToneColor(TONE_WARN));
			DrawDemoText("Press O to pick another folder, or drop one (or a model)", x, cy + 40, 20, ToneColor(TONE_TEXT));
			DrawDemoText("onto this window", x, cy + 68, 20, ToneColor(TONE_TEXT));
		}
		else if (!file.modelOk) DrawDemoText("raylib couldn't load this one: the pages say what's in it", x, 64, 16, ToneColor(TONE_WARN));
		DrawDemoText("drag turn   right-drag slide   wheel zoom   up/down model   1-7 page   tab the panel", x, (int)H - 46, 16, ToneColor(TONE_DIM));
		double pagesMB = 0;
		for (int p = 0; p < PAGE_COUNT; p++) pagesMB += pages[p].arena ? pages[p].arena->pos / 1048576.0 : 0;
		DrawDemoText(TextFormat("arenas: %s   pages %.1f MB   %s", MemoryText(file.arena), pagesMB, MemoryText(frame)), x, (int)H - 26, 16, ToneColor(TONE_DIM));
		DrawDemoFPS((int)(viewArea.x + viewArea.width) - 80, 12);
		UIDraw(&ui);
		EndDrawing();

		if (shot && ++shotFrames % 40 == 0)   // (40 frames apart: the FPS counter settles between pictures)
		{
			TakeScreenshot(TextFormat("shot_%d.png", shotStep));
			if (++shotStep > PAGE_COUNT) break;
		}
	}
	UnloadFile(&file);
	if (file.arena) ArenaRelease(file.arena);
	for (int p = 0; p < PAGE_COUNT; p++) FreePage(&pages[p]);
	if (v.canvas.id) UnloadRenderTexture(v.canvas);
	UnloadShader(v.shader);
	if (list.files.paths) UnloadDirectoryFiles(list.files);
	if (list.arena) ArenaRelease(list.arena);
	if (browser.arena) ArenaRelease(browser.arena);
	ArenaRelease(frame);
	ArenaRelease(program);
	CloseWindow();
	return 0;
}
