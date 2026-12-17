// info.c: everything in a glTF file, as pages of text. Each page walks one part of cgltf's
// data: the nodes, the meshes and their vertex attributes, the materials, the images, the
// skins and animations, and the JSON itself (what the rest is read from).
#include "viewer.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char* PAGE_NAMES[PAGE_COUNT] = { "Overview", "Nodes", "Meshes", "Materials", "Textures", "Animation", "JSON" };

// ---------------------------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------------------------

static Line* NewLine(Page* page)
{
	if (!page->arena) page->arena = ArenaAlloc(1ull << 30, "page");   // (address space: free until used)
	// (at the Line's own alignment, not the arena's 16: one array needs them back to back)
	Line* line = (Line*)ArenaPushAligned(page->arena, sizeof(Line), _Alignof(Line));
	if (page->count == 0) page->lines = line;   // (the page's arena holds nothing else: they're one array)
	page->count++;
	line->tone = TONE_TEXT;
	line->image = -1;
	line->text[0] = 0;
	return line;
}

static void Add(Page* page, Tone tone, const char* format, ...)
{
	Line* line = NewLine(page);
	line->tone = (unsigned char)tone;
	va_list args;
	va_start(args, format);
	vsnprintf(line->text, sizeof(line->text), format, args);
	va_end(args);
}

static void Gap(Page* page) { Add(page, TONE_TEXT, ""); }

void FreePage(Page* page)
{
	if (page->arena) ArenaRelease(page->arena);
	*page = (Page){ 0 };
}

void ClearPage(Page* page)
{
	if (page->arena) ArenaClear(page->arena);
	page->lines = NULL;
	page->count = 0;
	page->scroll = 0;
}

// ---------------------------------------------------------------------------------------------
// Names for cgltf's numbers
// ---------------------------------------------------------------------------------------------

static const char* Name(const char* name) { return name && name[0] ? name : "(unnamed)"; }

static const char* ResultName(cgltf_result r)
{
	static const char* NAMES[] = { "ok", "data too short", "unknown format", "invalid json", "invalid gltf",
		"invalid options", "file not found", "io error", "out of memory", "legacy gltf" };
	return (int)r >= 0 && (int)r < (int)(sizeof(NAMES) / sizeof(NAMES[0])) ? NAMES[r] : "?";
}

static const char* TypeName(cgltf_type t)
{
	static const char* NAMES[] = { "?", "scalar", "vec2", "vec3", "vec4", "mat2", "mat3", "mat4" };
	return (int)t < 8 ? NAMES[t] : "?";
}

static const char* ComponentName(cgltf_component_type c)
{
	static const char* NAMES[] = { "?", "i8", "u8", "i16", "u16", "u32", "f32" };
	return (int)c < 7 ? NAMES[c] : "?";
}

static const char* PrimitiveName(cgltf_primitive_type t)
{
	static const char* NAMES[] = { "?", "points", "lines", "line loop", "line strip", "triangles", "triangle strip", "triangle fan" };
	return (int)t < 8 ? NAMES[t] : "?";
}

static const char* PathName(cgltf_animation_path_type p)
{
	static const char* NAMES[] = { "?", "translation", "rotation", "scale", "morph weights" };
	return (int)p < 5 ? NAMES[p] : "?";
}

static const char* InterpolationName(cgltf_interpolation_type i)
{
	static const char* NAMES[] = { "linear", "step", "cubic spline" };
	return (int)i < 3 ? NAMES[i] : "?";
}

// Samplers keep OpenGL's numbers
static const char* GlName(int value)
{
	switch (value)
	{
		case 0: return "default";
		case 9728: return "nearest";
		case 9729: return "linear";
		case 9984: return "nearest, nearest mip";
		case 9985: return "linear, nearest mip";
		case 9986: return "nearest, linear mip";
		case 9987: return "linear, linear mip";
		case 33071: return "clamp";
		case 33648: return "mirrored repeat";
		case 10497: return "repeat";
		default: return "?";
	}
}

static const char* Bytes(double bytes)
{
	static char text[4][32];
	static int next;
	char* t = text[next++ % 4];
	if (bytes >= 1 << 20) snprintf(t, 32, "%.2f MB", bytes / (1 << 20));
	else if (bytes >= 1 << 10) snprintf(t, 32, "%.1f KB", bytes / (1 << 10));
	else snprintf(t, 32, "%.0f bytes", bytes);
	return t;
}

// An accessor's min/max, as many numbers as it has components
static void MinMax(char* out, int size, const cgltf_accessor* a)
{
	out[0] = 0;
	if (!a->has_min || !a->has_max) return;
	int n = (int)cgltf_num_components(a->type);
	if (n > 4) return;
	char lo[80] = "", hi[80] = "";
	for (int i = 0; i < n; i++)
	{
		snprintf(lo + strlen(lo), sizeof(lo) - strlen(lo), "%s%.3g", i ? " " : "", a->min[i]);
		snprintf(hi + strlen(hi), sizeof(hi) - strlen(hi), "%s%.3g", i ? " " : "", a->max[i]);
	}
	snprintf(out, size, "  min (%s) max (%s)", lo, hi);
}

// Extras: free-form JSON a tool or artist attached (Blender puts custom properties here)
static void AddExtras(Page* page, const char* indent, const cgltf_extras* extras)
{
	if (!extras->data) return;
	char text[150];
	snprintf(text, sizeof(text), "%s", extras->data);
	for (char* c = text; *c; c++) if (*c == '\n' || *c == '\t') *c = ' ';
	Add(page, TONE_DIM, "%sextras %s%s", indent, text, strlen(extras->data) >= sizeof(text) ? "..." : "");
}

static int PrimitiveTriangles(const cgltf_primitive* p)
{
	int n = p->indices ? (int)p->indices->count : 0;
	if (!p->indices) for (cgltf_size a = 0; a < p->attributes_count; a++) if (p->attributes[a].type == cgltf_attribute_type_position) n = (int)p->attributes[a].data->count;
	switch (p->type)
	{
		case cgltf_primitive_type_triangles: return n / 3;
		case cgltf_primitive_type_triangle_strip:
		case cgltf_primitive_type_triangle_fan: return n > 2 ? n - 2 : 0;
		default: return 0;
	}
}

static int PrimitiveVertices(const cgltf_primitive* p)
{
	for (cgltf_size a = 0; a < p->attributes_count; a++) if (p->attributes[a].type == cgltf_attribute_type_position) return (int)p->attributes[a].data->count;
	return 0;
}

// ---------------------------------------------------------------------------------------------
// The pages
// ---------------------------------------------------------------------------------------------

static void BuildOverview(Page* page, const LoadedFile* f)
{
	const cgltf_data* d = f->gltf;
	Add(page, TONE_HEAD, "FILE");
	Add(page, TONE_TEXT, "%s", f->path);
	Add(page, TONE_TEXT, "%s, %s", d->file_type == cgltf_file_type_glb ? "GLB (binary: JSON and data in one file)" : "glTF (JSON, data in separate files)", Bytes((double)f->bytes));
	Add(page, TONE_DIM, "JSON %s%s", Bytes((double)d->json_size), d->bin ? TextFormat(", binary chunk %s", Bytes((double)d->bin_size)) : "");
	Add(page, f->validateResult == cgltf_result_success ? TONE_GOOD : TONE_WARN, "parsed in %.1f ms, validation: %s", f->parseMs, ResultName(f->validateResult));
	Gap(page);
	Add(page, TONE_HEAD, "ASSET");
	Add(page, TONE_TEXT, "glTF version %s%s", d->asset.version ? d->asset.version : "?", d->asset.min_version ? TextFormat(" (needs at least %s)", d->asset.min_version) : "");
	Add(page, TONE_TEXT, "made by %s", d->asset.generator ? d->asset.generator : "(not said)");
	if (d->asset.copyright) Add(page, TONE_TEXT, "copyright %s", d->asset.copyright);
	AddExtras(page, "", &d->asset.extras);
	if (d->extensions_used_count)
	{
		Add(page, TONE_TEXT, "extensions used:");
		for (cgltf_size i = 0; i < d->extensions_used_count; i++) Add(page, TONE_DIM, "  %s", d->extensions_used[i]);
	}
	for (cgltf_size i = 0; i < d->extensions_required_count; i++) Add(page, TONE_WARN, "  required: %s", d->extensions_required[i]);
	Gap(page);

	Add(page, TONE_HEAD, "CONTENTS");
	int vertices = 0, triangles = 0, primitives = 0;
	for (cgltf_size m = 0; m < d->meshes_count; m++)
		for (cgltf_size p = 0; p < d->meshes[m].primitives_count; p++)
		{
			vertices += PrimitiveVertices(&d->meshes[m].primitives[p]);
			triangles += PrimitiveTriangles(&d->meshes[m].primitives[p]);
			primitives++;
		}
	Add(page, TONE_TEXT, "%d vertices, %d triangles", vertices, triangles);
	Vector3 size = { f->bounds.max.x - f->bounds.min.x, f->bounds.max.y - f->bounds.min.y, f->bounds.max.z - f->bounds.min.z };
	if (f->modelOk) Add(page, TONE_TEXT, "size %.3g x %.3g x %.3g (x y z, in the file's units: meters by the spec)", size.x, size.y, size.z);
	Add(page, TONE_TEXT, "%d scenes, %d nodes, %d meshes (%d primitives)", (int)d->scenes_count, (int)d->nodes_count, (int)d->meshes_count, primitives);
	Add(page, TONE_TEXT, "%d materials, %d textures, %d images, %d samplers", (int)d->materials_count, (int)d->textures_count, (int)d->images_count, (int)d->samplers_count);
	Add(page, TONE_TEXT, "%d skins, %d animations, %d cameras, %d lights", (int)d->skins_count, (int)d->animations_count, (int)d->cameras_count, (int)d->lights_count);
	Add(page, TONE_DIM, "%d accessors, %d buffer views, %d buffers%s", (int)d->accessors_count, (int)d->buffer_views_count, (int)d->buffers_count,
		d->variants_count ? TextFormat(", %d material variants", (int)d->variants_count) : "");
	for (cgltf_size i = 0; i < d->buffers_count; i++)
	{
		const char* uri = d->buffers[i].uri;
		bool inline64 = uri && strncmp(uri, "data:", 5) == 0;
		Add(page, TONE_DIM, "  buffer %d: %s, %s", (int)i, Bytes((double)d->buffers[i].size), !uri ? "the GLB's binary chunk" : inline64 ? "inline (base64 in the JSON)" : uri);
	}
	for (cgltf_size i = 0; i < d->cameras_count; i++)
	{
		const cgltf_camera* c = &d->cameras[i];
		if (c->type == cgltf_camera_type_perspective)
			Add(page, TONE_TEXT, "camera %s: perspective, %.1f degrees vertical, near %.3g", Name(c->name), c->data.perspective.yfov * RAD2DEG, c->data.perspective.znear);
		else Add(page, TONE_TEXT, "camera %s: orthographic", Name(c->name));
	}
	for (cgltf_size i = 0; i < d->lights_count; i++)
	{
		const cgltf_light* l = &d->lights[i];
		static const char* TYPES[] = { "?", "directional", "point", "spot" };
		Add(page, TONE_TEXT, "light %s: %s, color (%.2f %.2f %.2f), intensity %.3g%s", Name(l->name), TYPES[l->type < 4 ? l->type : 0],
			l->color[0], l->color[1], l->color[2], l->intensity, l->range > 0 ? TextFormat(", range %.3g", l->range) : "");
	}
	for (cgltf_size i = 0; i < d->variants_count; i++) Add(page, TONE_DIM, "  variant %d: %s", (int)i, Name(d->variants[i].name));
	Gap(page);

	// The same file through raylib's LoadModel: what a game gets
	Add(page, TONE_HEAD, "AS RAYLIB LOADS IT");
	if (!f->modelOk) { Add(page, TONE_WARN, "LoadModel failed"); return; }
	const Model* m = &f->model;
	Add(page, TONE_TEXT, "LoadModel took %.1f ms: %d meshes (one per primitive), %d materials, %d bones, %d clips", f->loadMs, m->meshCount, m->materialCount, m->boneCount, f->clipCount);
	Add(page, TONE_DIM, "(raylib flattens the node tree: every mesh is moved to where its node puts it)");
	for (int i = 0; i < m->meshCount; i++)
	{
		const Mesh* mesh = &m->meshes[i];
		Add(page, TONE_TEXT, "mesh %d: %d vertices, %d triangles, material %d", i, mesh->vertexCount, mesh->triangleCount, m->meshMaterial ? m->meshMaterial[i] : 0);
		Add(page, TONE_DIM, "  arrays:%s%s%s%s%s%s%s%s", mesh->normals ? " normals" : "", mesh->tangents ? " tangents" : "", mesh->texcoords ? " uv" : "",
			mesh->texcoords2 ? " uv2" : "", mesh->colors ? " colors" : "", mesh->indices ? " indices" : "", mesh->boneIds ? " bone-ids" : "", mesh->boneWeights ? " bone-weights" : "");
		if (mesh->vertexCount >= 65536 && mesh->indices) Add(page, TONE_WARN, "  over 65535 vertices with 16-bit indices: raylib can't index all of them");
	}
}

// The node tree: each node's name, what's attached to it, and where it puts its children
static void AddNode(Page* page, const cgltf_node* n, int depth, const bool* joint, const cgltf_data* d)
{
	char indent[64];
	int spaces = depth * 2 < 60 ? depth * 2 : 60;
	memset(indent, ' ', spaces);
	indent[spaces] = 0;
	char tags[120] = "";
	if (n->mesh) snprintf(tags + strlen(tags), sizeof(tags) - strlen(tags), "  [mesh %s]", Name(n->mesh->name));
	if (n->skin) snprintf(tags + strlen(tags), sizeof(tags) - strlen(tags), "  [skin %s]", Name(n->skin->name));
	if (n->camera) snprintf(tags + strlen(tags), sizeof(tags) - strlen(tags), "  [camera]");
	if (n->light) snprintf(tags + strlen(tags), sizeof(tags) - strlen(tags), "  [light]");
	if (joint[cgltf_node_index(d, n)]) snprintf(tags + strlen(tags), sizeof(tags) - strlen(tags), "  [joint]");
	Add(page, TONE_TEXT, "%s%s%s", indent, Name(n->name), tags);
	char where[160] = "";
	if (n->has_matrix) snprintf(where, sizeof(where), "matrix, translation (%.3g %.3g %.3g)", n->matrix[12], n->matrix[13], n->matrix[14]);
	if (n->has_translation) snprintf(where + strlen(where), sizeof(where) - strlen(where), "T (%.3g %.3g %.3g) ", n->translation[0], n->translation[1], n->translation[2]);
	if (n->has_rotation) snprintf(where + strlen(where), sizeof(where) - strlen(where), "R (%.2f %.2f %.2f %.2f) ", n->rotation[0], n->rotation[1], n->rotation[2], n->rotation[3]);
	if (n->has_scale) snprintf(where + strlen(where), sizeof(where) - strlen(where), "S (%.3g %.3g %.3g)", n->scale[0], n->scale[1], n->scale[2]);
	if (where[0]) Add(page, TONE_DIM, "%s  %s", indent, where);
	AddExtras(page, TextFormat("%s  ", indent), &n->extras);
	for (cgltf_size c = 0; c < n->children_count; c++) AddNode(page, n->children[c], depth + 1, joint, d);
}

static void BuildNodes(Page* page, const LoadedFile* f)
{
	const cgltf_data* d = f->gltf;
	// (a scratch arena: memory for the length of this function, freed by ArenaTempEnd)
	ArenaTemp scratch = GetScratch(NULL, 0);
	bool* joint = PushArrayZero(scratch.arena, bool, d->nodes_count + 1);
	for (cgltf_size s = 0; s < d->skins_count; s++)
		for (cgltf_size j = 0; j < d->skins[s].joints_count; j++) joint[cgltf_node_index(d, d->skins[s].joints[j])] = true;
	Add(page, TONE_DIM, "T translation, R rotation (a quaternion: x y z w), S scale; each relative to its parent");
	for (cgltf_size s = 0; s < d->scenes_count; s++)
	{
		Gap(page);
		Add(page, TONE_HEAD, "SCENE %s%s", Name(d->scenes[s].name), &d->scenes[s] == d->scene ? " (the default)" : "");
		for (cgltf_size n = 0; n < d->scenes[s].nodes_count; n++) AddNode(page, d->scenes[s].nodes[n], 0, joint, d);
	}
	// Nodes no scene reaches (some exporters leave them; a viewer showing scenes skips them)
	bool header = false;
	for (cgltf_size n = 0; n < d->nodes_count; n++)
	{
		const cgltf_node* node = &d->nodes[n];
		if (node->parent) continue;
		bool inScene = false;
		for (cgltf_size s = 0; s < d->scenes_count && !inScene; s++)
			for (cgltf_size k = 0; k < d->scenes[s].nodes_count; k++) inScene = inScene || d->scenes[s].nodes[k] == node;
		if (inScene) continue;
		if (!header) { Gap(page); Add(page, TONE_HEAD, "NOT IN ANY SCENE"); header = true; }
		AddNode(page, node, 0, joint, d);
	}
	ReleaseScratch(scratch);
}

static void BuildMeshes(Page* page, const LoadedFile* f)
{
	const cgltf_data* d = f->gltf;
	Add(page, TONE_DIM, "a mesh is primitives (one material each); a primitive is vertex attributes (accessors: typed arrays)");
	for (cgltf_size m = 0; m < d->meshes_count; m++)
	{
		const cgltf_mesh* mesh = &d->meshes[m];
		Gap(page);
		Add(page, TONE_HEAD, "MESH %d  %s", (int)m, Name(mesh->name));
		if (mesh->weights_count) Add(page, TONE_TEXT, "%d morph targets%s", (int)mesh->weights_count, mesh->target_names_count ? ":" : "");
		for (cgltf_size t = 0; t < mesh->target_names_count; t++) Add(page, TONE_DIM, "  %s = %.2f", mesh->target_names[t], t < mesh->weights_count ? mesh->weights[t] : 0.0f);
		AddExtras(page, "", &mesh->extras);
		for (cgltf_size p = 0; p < mesh->primitives_count; p++)
		{
			const cgltf_primitive* prim = &mesh->primitives[p];
			Add(page, TONE_TEXT, "primitive %d: %s, %d vertices, %d triangles, material %s", (int)p, PrimitiveName(prim->type),
				PrimitiveVertices(prim), PrimitiveTriangles(prim), prim->material ? Name(prim->material->name) : "(none: the default)");
			if (prim->indices) Add(page, TONE_DIM, "  indices      %d x %s", (int)prim->indices->count, ComponentName(prim->indices->component_type));
			else Add(page, TONE_DIM, "  no indices: every 3 vertices a triangle");
			for (cgltf_size a = 0; a < prim->attributes_count; a++)
			{
				const cgltf_attribute* at = &prim->attributes[a];
				const cgltf_accessor* acc = at->data;
				char range[200];
				MinMax(range, sizeof(range), acc);
				Add(page, TONE_DIM, "  %-12s %d x %s %s%s%s%s", at->name, (int)acc->count, TypeName(acc->type), ComponentName(acc->component_type),
					acc->normalized ? " normalized" : "", acc->is_sparse ? " sparse" : "", range);
			}
			if (prim->targets_count) Add(page, TONE_DIM, "  %d morph targets", (int)prim->targets_count);
			if (prim->has_draco_mesh_compression) Add(page, TONE_WARN, "  Draco compressed (raylib can't read it)");
			if (prim->mappings_count) Add(page, TONE_DIM, "  %d material variant mappings", (int)prim->mappings_count);
		}
	}
}

static void AddTextureView(Page* page, const char* slot, const cgltf_texture_view* v, const cgltf_data* d)
{
	if (!v->texture) return;
	const cgltf_image* image = v->texture->image ? v->texture->image : v->texture->basisu_image ? v->texture->basisu_image : v->texture->webp_image;
	Add(page, TONE_TEXT, "  %-18s texture %d: image %s%s", slot, (int)cgltf_texture_index(d, v->texture),
		image ? Name(image->name ? image->name : image->uri) : "?", v->texcoord ? TextFormat(", uv set %d", v->texcoord) : "");
	if (v->scale != 1.0f) Add(page, TONE_DIM, "  %-18s scale/strength %.3g", "", v->scale);
	if (v->has_transform)
		Add(page, TONE_DIM, "  %-18s transformed: offset (%.3g %.3g), rotation %.3g, scale (%.3g %.3g)", "",
			v->transform.offset[0], v->transform.offset[1], v->transform.rotation, v->transform.scale[0], v->transform.scale[1]);
}

static void BuildMaterials(Page* page, const LoadedFile* f)
{
	const cgltf_data* d = f->gltf;
	Add(page, TONE_DIM, "glTF materials are physically based: a base color, metal or not, rough or polished");
	for (cgltf_size i = 0; i < d->materials_count; i++)
	{
		const cgltf_material* m = &d->materials[i];
		Gap(page);
		Add(page, TONE_HEAD, "MATERIAL %d  %s", (int)i, Name(m->name));
		static const char* ALPHA[] = { "opaque", "cut out (mask)", "blended" };
		Add(page, TONE_TEXT, "%s%s%s%s", ALPHA[m->alpha_mode < 3 ? m->alpha_mode : 0],
			m->alpha_mode == cgltf_alpha_mode_mask ? TextFormat(" at alpha %.2f", m->alpha_cutoff) : "", m->double_sided ? ", two-sided" : "", m->unlit ? ", unlit" : "");
		if (m->has_pbr_metallic_roughness)
		{
			const cgltf_pbr_metallic_roughness* p = &m->pbr_metallic_roughness;
			Add(page, TONE_TEXT, "base color (%.2f %.2f %.2f %.2f), metallic %.2f, roughness %.2f",
				p->base_color_factor[0], p->base_color_factor[1], p->base_color_factor[2], p->base_color_factor[3], p->metallic_factor, p->roughness_factor);
			AddTextureView(page, "base color", &p->base_color_texture, d);
			AddTextureView(page, "metal/rough", &p->metallic_roughness_texture, d);
		}
		if (m->has_pbr_specular_glossiness)
		{
			const cgltf_pbr_specular_glossiness* p = &m->pbr_specular_glossiness;
			Add(page, TONE_TEXT, "specular-glossiness: diffuse (%.2f %.2f %.2f), glossiness %.2f", p->diffuse_factor[0], p->diffuse_factor[1], p->diffuse_factor[2], p->glossiness_factor);
			AddTextureView(page, "diffuse", &p->diffuse_texture, d);
		}
		AddTextureView(page, "normal map", &m->normal_texture, d);
		AddTextureView(page, "occlusion", &m->occlusion_texture, d);
		float e = m->has_emissive_strength ? m->emissive_strength.emissive_strength : 1.0f;
		if (m->emissive_factor[0] + m->emissive_factor[1] + m->emissive_factor[2] > 0)
			Add(page, TONE_TEXT, "glows: emissive (%.2f %.2f %.2f) x %.3g", m->emissive_factor[0], m->emissive_factor[1], m->emissive_factor[2], e);
		AddTextureView(page, "emissive", &m->emissive_texture, d);
		char ext[200] = "";
		const char* names[] = { "clearcoat", "transmission", "volume", "ior", "specular", "sheen", "iridescence", "anisotropy", "dispersion" };
		bool has[] = { m->has_clearcoat, m->has_transmission, m->has_volume, m->has_ior, m->has_specular, m->has_sheen, m->has_iridescence, m->has_anisotropy, m->has_dispersion };
		for (int k = 0; k < 9; k++) if (has[k]) snprintf(ext + strlen(ext), sizeof(ext) - strlen(ext), " %s", names[k]);
		if (ext[0]) Add(page, TONE_DIM, "extensions:%s", ext);
		AddExtras(page, "", &m->extras);
	}
	// What raylib kept of them: a color and a texture per map slot
	if (f->modelOk)
	{
		Gap(page);
		Add(page, TONE_HEAD, "AS RAYLIB LOADS THEM");
		static const char* MAPS[] = { "albedo", "metalness", "normal", "roughness", "occlusion", "emission", "height", "cubemap", "irradiance", "prefilter", "brdf" };
		for (int i = 0; i < f->model.materialCount; i++)
		{
			const Material* m = &f->model.materials[i];
			char maps[200] = "";
			for (int k = 0; k < 11; k++)
				if (m->maps[k].texture.id > 1) snprintf(maps + strlen(maps), sizeof(maps) - strlen(maps), " %s %dx%d", MAPS[k], m->maps[k].texture.width, m->maps[k].texture.height);
			Color c = m->maps[MATERIAL_MAP_ALBEDO].color;
			Add(page, TONE_TEXT, "material %d: color (%d %d %d %d)%s", i, c.r, c.g, c.b, c.a, maps[0] ? "," : ", no textures");
			if (maps[0]) Add(page, TONE_DIM, "  %s", maps);
		}
	}
}

static void BuildTextures(Page* page, const LoadedFile* f)
{
	const cgltf_data* d = f->gltf;
	Add(page, TONE_HEAD, "IMAGES");
	if (!d->images_count) Add(page, TONE_DIM, "none: colors come from the materials (or the vertices)");
	for (cgltf_size i = 0; i < d->images_count; i++)
	{
		const cgltf_image* im = &d->images[i];
		Line* line = NewLine(page);
		line->image = (short)i;
		const Texture2D* t = (int)i < f->imageCount ? &f->images[i] : NULL;
		const char* where = im->buffer_view ? TextFormat("in buffer view %d (%s)", (int)cgltf_buffer_view_index(d, im->buffer_view), Bytes((double)im->buffer_view->size))
			: im->uri && strncmp(im->uri, "data:", 5) == 0 ? "inline (base64)" : im->uri ? im->uri : "?";
		snprintf(line->text, sizeof(line->text), "%d  %s|%s|%s%s", (int)i, Name(im->name), where, im->mime_type ? im->mime_type : "",
			t && t->id ? TextFormat("  %d x %d", t->width, t->height) : "  (couldn't decode)");
	}
	Gap(page);
	Add(page, TONE_HEAD, "TEXTURES");
	Add(page, TONE_DIM, "a texture is an image and a sampler (how it's filtered and repeated)");
	for (cgltf_size i = 0; i < d->textures_count; i++)
	{
		const cgltf_texture* t = &d->textures[i];
		Add(page, TONE_TEXT, "%d  %s: image %d%s%s", (int)i, Name(t->name), t->image ? (int)cgltf_image_index(d, t->image) : -1,
			t->has_basisu ? " (KTX2 / Basis variant)" : "", t->has_webp ? " (WebP variant)" : "");
		if (t->sampler)
			Add(page, TONE_DIM, "   magnify %s, minify %s, wrap %s / %s", GlName(t->sampler->mag_filter), GlName(t->sampler->min_filter), GlName(t->sampler->wrap_s), GlName(t->sampler->wrap_t));
		else Add(page, TONE_DIM, "   no sampler: linear, repeat");
	}
}

static float AnimationLength(const cgltf_animation* a)
{
	float length = 0;
	for (cgltf_size s = 0; s < a->samplers_count; s++)
	{
		const cgltf_accessor* in = a->samplers[s].input;
		float last = 0;
		if (in->has_max) last = in->max[0];
		else if (in->count) cgltf_accessor_read_float(in, in->count - 1, &last, 1);
		length = fmaxf(length, last);
	}
	return length;
}

void BuildAnimationPage(Page* page, const LoadedFile* f, int clip)
{
	ClearPage(page);
	const cgltf_data* d = f->gltf;
	if (!d) return;
	Add(page, TONE_HEAD, "SKINS");
	if (!d->skins_count) Add(page, TONE_DIM, "none: nothing in this file bends");
	for (cgltf_size s = 0; s < d->skins_count; s++)
	{
		const cgltf_skin* skin = &d->skins[s];
		Add(page, TONE_TEXT, "%s: %d joints, root %s, %s", Name(skin->name), (int)skin->joints_count, skin->skeleton ? Name(skin->skeleton->name) : "(not said)",
			skin->inverse_bind_matrices ? "inverse bind matrices given" : "no inverse bind matrices (identity)");
		char row[170] = "";
		for (cgltf_size j = 0; j < skin->joints_count; j++)
		{
			const char* name = Name(skin->joints[j]->name);
			if (strlen(row) + strlen(name) + 4 >= 96) { Add(page, TONE_DIM, "  %s", row); row[0] = 0; }
			snprintf(row + strlen(row), sizeof(row) - strlen(row), "%s%s", row[0] ? ", " : "", name);
		}
		if (row[0]) Add(page, TONE_DIM, "  %s", row);
	}
	if (f->modelOk && f->model.boneCount > 0)
		Add(page, TONE_DIM, "raylib: %d bones%s", f->model.boneCount, f->model.boneCount > 128 ? " (over the viewer's 128: drawn unskinned)" : "");
	Gap(page);
	Add(page, TONE_HEAD, "ANIMATIONS");
	if (!d->animations_count) Add(page, TONE_DIM, "none");
	Add(page, TONE_DIM, "(the one playing is opened up: the View panel, or , and . to change it)");
	for (cgltf_size a = 0; a < d->animations_count; a++)
	{
		const cgltf_animation* anim = &d->animations[a];
		int counts[5] = { 0 };
		for (cgltf_size c = 0; c < anim->channels_count; c++) counts[anim->channels[c].target_path < 5 ? anim->channels[c].target_path : 0]++;
		bool playing = (int)a == clip;
		Add(page, playing ? TONE_GOOD : TONE_TEXT, "%s%d  %s  %.2f s, %d channels (%d move, %d turn, %d scale%s)", playing ? "> " : "", (int)a, Name(anim->name), AnimationLength(anim),
			(int)anim->channels_count, counts[1], counts[2], counts[3], counts[4] ? TextFormat(", %d morph", counts[4]) : "");
		if (playing)
		{
			if ((int)a < f->clipCount) Add(page, TONE_DIM, "    raylib samples it into %d frames", f->clips[a].frameCount);
			for (cgltf_size c = 0; c < anim->channels_count; c++)
			{
				const cgltf_animation_channel* ch = &anim->channels[c];
				Add(page, TONE_DIM, "    %-28s %-12s %d keys, %s", ch->target_node ? Name(ch->target_node->name) : "?", PathName(ch->target_path),
					(int)ch->sampler->input->count, InterpolationName(ch->sampler->interpolation));
			}
		}
	}
}

// The JSON, indented: everything above is read from this (and the binary data it points into)
static void BuildJson(Page* page, const LoadedFile* f)
{
	const char* json = f->gltf->json;
	size_t size = f->gltf->json_size;
	char line[176];
	int length = 0, indent = 0, stringLength = 0;
	bool inString = false, escaped = false;
	#define FLUSH() do { if (length > 0) { line[length] = 0; Add(page, TONE_TEXT, "%s", line); } length = 0; for (int k = 0; k < indent * 2 && k < 60; k++) line[length++] = ' '; } while (0)
	#define PUT(c) do { if (length >= 170) FLUSH(); line[length++] = (c); } while (0)
	FLUSH();
	for (size_t i = 0; i < size && page->count < 400000; i++)
	{
		char c = json[i];
		if (inString)
		{
			// (long strings, base64 data above all, cut short)
			if (stringLength < 90) PUT(c);
			else if (stringLength == 90) { PUT('.'); PUT('.'); PUT('.'); }
			stringLength++;
			if (escaped) escaped = false;
			else if (c == '\\') escaped = true;
			else if (c == '"') { inString = false; if (stringLength > 90) PUT('"'); }
			continue;
		}
		switch (c)
		{
			case '"': inString = true; stringLength = 1; PUT(c); break;
			case '{': case '[': PUT(c); indent++; FLUSH(); break;
			case '}': case ']': indent--; FLUSH(); PUT(c); break;
			case ',': PUT(c); FLUSH(); break;
			case ':': PUT(':'); PUT(' '); break;
			case ' ': case '\n': case '\r': case '\t': break;
			default: PUT(c);
		}
	}
	FLUSH();
	#undef PUT
	#undef FLUSH
}

void BuildPages(Page pages[PAGE_COUNT], const LoadedFile* f, int clip)
{
	for (int p = 0; p < PAGE_COUNT; p++) ClearPage(&pages[p]);
	if (!f->gltf)
	{
		Add(&pages[PAGE_OVERVIEW], TONE_WARN, "%s", f->path);
		Add(&pages[PAGE_OVERVIEW], TONE_WARN, "couldn't read it: %s", ResultName(f->parseResult));
		return;
	}
	BuildOverview(&pages[PAGE_OVERVIEW], f);
	BuildNodes(&pages[PAGE_NODES], f);
	BuildMeshes(&pages[PAGE_MESHES], f);
	BuildMaterials(&pages[PAGE_MATERIALS], f);
	BuildTextures(&pages[PAGE_TEXTURES], f);
	BuildAnimationPage(&pages[PAGE_ANIMATION], f, clip);
	BuildJson(&pages[PAGE_JSON], f);
}
