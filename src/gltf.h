// gltf.h: cgltf (src/cgltf.h, MIT, by Johannes Kuhlmann; version 1.14, from raylib's sources), under
// names of our own.
//
// raylib has cgltf inside it, but its copy is whatever version raylib was built with: its
// structs may not match this header. So the viewer compiles its own (gltf.c), and renames
// every function so the linker never mixes up the two.
#ifndef VIEWER_GLTF_H
#define VIEWER_GLTF_H

#define cgltf_accessor_index viewer_cgltf_accessor_index
#define cgltf_accessor_read_float viewer_cgltf_accessor_read_float
#define cgltf_accessor_read_index viewer_cgltf_accessor_read_index
#define cgltf_accessor_read_uint viewer_cgltf_accessor_read_uint
#define cgltf_accessor_unpack_floats viewer_cgltf_accessor_unpack_floats
#define cgltf_accessor_unpack_indices viewer_cgltf_accessor_unpack_indices
#define cgltf_animation_channel_index viewer_cgltf_animation_channel_index
#define cgltf_animation_index viewer_cgltf_animation_index
#define cgltf_animation_sampler_index viewer_cgltf_animation_sampler_index
#define cgltf_buffer_index viewer_cgltf_buffer_index
#define cgltf_buffer_view_data viewer_cgltf_buffer_view_data
#define cgltf_buffer_view_index viewer_cgltf_buffer_view_index
#define cgltf_calc_size viewer_cgltf_calc_size
#define cgltf_camera_index viewer_cgltf_camera_index
#define cgltf_component_size viewer_cgltf_component_size
#define cgltf_copy_extras_json viewer_cgltf_copy_extras_json
#define cgltf_decode_string viewer_cgltf_decode_string
#define cgltf_decode_uri viewer_cgltf_decode_uri
#define cgltf_free viewer_cgltf_free
#define cgltf_image_index viewer_cgltf_image_index
#define cgltf_light_index viewer_cgltf_light_index
#define cgltf_load_buffer_base64 viewer_cgltf_load_buffer_base64
#define cgltf_load_buffers viewer_cgltf_load_buffers
#define cgltf_material_index viewer_cgltf_material_index
#define cgltf_mesh_index viewer_cgltf_mesh_index
#define cgltf_node_index viewer_cgltf_node_index
#define cgltf_node_transform_local viewer_cgltf_node_transform_local
#define cgltf_node_transform_world viewer_cgltf_node_transform_world
#define cgltf_num_components viewer_cgltf_num_components
#define cgltf_parse viewer_cgltf_parse
#define cgltf_parse_file viewer_cgltf_parse_file
#define cgltf_parse_json viewer_cgltf_parse_json
#define cgltf_sampler_index viewer_cgltf_sampler_index
#define cgltf_scene_index viewer_cgltf_scene_index
#define cgltf_skin_index viewer_cgltf_skin_index
#define cgltf_texture_index viewer_cgltf_texture_index
#define cgltf_validate viewer_cgltf_validate

#include "cgltf.h"

#endif
