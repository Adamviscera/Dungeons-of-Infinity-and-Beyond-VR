// Procedural 3D VR meshes, math helpers, and GLES2 shaders for Quest 3 VR
// (Link 6DoF arms/hands/items, laser pointer, and comfort vignette).
#pragma once

#include <cstdint>
#include <vector>

#include "core/vr_state.h"

namespace beyond {
namespace vr_assets {

struct Mat4 {
    float m[16] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1,
    };
};

struct VrVertex {
    float x, y, z;
    float nx, ny, nz;
    float r, g, b;
};

Mat4 mat4_mul(const Mat4& a, const Mat4& b);
Mat4 mat4_from_quat_pos(float qx, float qy, float qz, float qw, float px, float py, float pz);
Mat4 mat4_view_from_quat_pos(float qx, float qy, float qz, float qw, float px, float py, float pz);
Mat4 mat4_proj_from_fov(float angle_left, float angle_right, float angle_up, float angle_down, float znear, float zfar);

// Extract yaw (clockwise from north), pitch (positive = looking down), and roll (head tilt) in degrees.
void quat_to_camera_angles(float qx, float qy, float qz, float qw, float& yaw_deg, float& pitch_deg, float& roll_deg);
float wrap_angle_deg(float deg);

// Procedural 3D meshes & native sprite voxel extrusion
std::vector<VrVertex> build_link_hand_mesh(bool is_right, bool include_default_gear = true);
std::vector<VrVertex> build_voxel_sword_mesh(const VrSpritePixels& px);
std::vector<VrVertex> build_voxel_shield_mesh(const VrSpritePixels& px);
std::vector<VrVertex> build_voxel_item_mesh(const VrSpritePixels& px);
std::vector<VrVertex> build_item_mesh(VrEquippedItem item);
std::vector<VrVertex> build_laser_mesh();

// GLES2 shader & VBO helpers (compiled only when BEYOND_QUEST_VR is defined)
#if defined(BEYOND_QUEST_VR)
uint32_t make_blit_program();
uint32_t make_lit3d_program();
uint32_t make_vignette_program();
uint32_t upload_mesh(const std::vector<VrVertex>& verts);
#endif

}  // namespace vr_assets
}  // namespace beyond
