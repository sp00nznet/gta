/*
 * gta2_view3d_vk_int.h - Android Vulkan internal cross-module interfaces for the 3D view.
 * Mirrors the #ifdef __OBJC__ Metal sections of src/macos/gta2_view3d_*.h using vkh_cmd_t* and vkh_tex_t*.
 */
#ifndef GTA2_VIEW3D_VK_INT_H
#define GTA2_VIEW3D_VK_INT_H

#include <stddef.h>
#include <stdint.h>
#include "vkh.h"
#include "gta2_cars3d.h"
#include "gta2_marks3d.h"
#include "gta2_sky.h"
#include "gta2_view3d.h"
#include "gta2_view3d_cars.h"
#include "gta2_view3d_corona.h"
#include "gta2_view3d_fx.h"
#include "gta2_view3d_map.h"
#include "gta2_view3d_marks.h"
#include "gta2_view3d_night.h"
#include "gta2_view3d_peds.h"
#include "gta2_view3d_props.h"
#include "gta2_view3d_rain.h"
#include "gta2_view3d_shadow.h"
#include "gta2_view3d_sky.h"
#include "gta2_view3d_water.h"

/* ---- the pass (gta2_view3d_vk.c), run by gta2_present_vk.c's gta2_world_drawn through hle_vk_at_target_ex: the
 * city drawn into color, the target's colour texture, on cmd outside a pass; nothing while the view has no city. ---- */
void v3d_vk_pass(vkh_cmd_t *cmd, vkh_tex_t *color);

/* ---- sky (gta2_view3d_sky_vk.c) ---- */
void gta2_view3d_sky_draw_vk(vkh_cmd_t *cmd, const float vp[16], const float view[16], const float eye[3]);
vkh_tex_t *gta2_view3d_sky_texture_vk(vkh_cmd_t *cmd, const char *name);

/* ---- night (gta2_view3d_sky_vk.c) ---- */
void gta2_view3d_night_frame_vk(vkh_cmd_t *cmd, const float eye[3]);

/* ---- rain (gta2_view3d_sky_vk.c) ---- */
void gta2_view3d_rain_draw_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const float view[16], const float eye[3],
                              const float tgt[3], const v3d_dmap_t *m, double game_t);

/* ---- water (gta2_view3d_world_vk.c) ---- */
int gta2_view3d_water_bind_vk(vkh_cmd_t *cmd);

/* ---- marks (gta2_view3d_world_vk.c) ---- */
void gta2_view3d_marks_start(void);
void gta2_view3d_marks_exit(void);
const g3k_cache_t *gta2_view3d_marks_cache(void);
vkh_tex_t *gta2_view3d_marks_texture_vk(vkh_cmd_t *cmd, int which);

/* ---- shadows & glows (gta2_view3d_world_vk.c) ---- */
int  gta2_view3d_shadow_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const v3d_dmap_t *map);
void gta2_view3d_shadow_box(float cx, float cy, float z, float heading, float half_len, float half_wid, float alpha, int tex);
void gta2_view3d_shadow_car(float cx, float cy, float z, float heading, float half_len, float half_wid, float alpha);
void gta2_view3d_shadow_ped(const float feet[3], float heading, float alpha);
void gta2_view3d_shadow_glow_textures_vk(vkh_tex_t *pool, vkh_tex_t *beam);
void gta2_view3d_shadow_glow(float cx, float cy, float z, float heading, float half_len, float half_wid, const float rgb[3],
                             float alpha, int kind);
/* A tyre mark (gta2_view3d_shadow.h's contract): 1 queued or faded out, its card left out; 0 the card stays. */
int gta2_view3d_shadow_skid(float cx, float cy, float z, float heading, float half_len, float half_wid, const float rgb[3],
                            float alpha);
void gta2_view3d_shadow_flush_vk(vkh_cmd_t *cmd);
void gta2_view3d_shadow_exit(void);
void gta2_view3d_shadow_set_strength(float s);

/* ---- coronas (gta2_view3d_world_vk.c) ---- */
int  gta2_view3d_corona_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const float view[16], float bright);
float gta2_view3d_corona_bright(void);
int  gta2_view3d_corona_slot_vk(vkh_tex_t *t);
vkh_tex_t *gta2_view3d_corona_glow_vk(void);
void gta2_view3d_corona_add(int slot, const float pos[3], float size, const float rgb[3], float intensity);
void gta2_view3d_corona_flush_vk(vkh_cmd_t *cmd);
void gta2_view3d_corona_exit(void);

/* ---- fx (gta2_view3d_world_vk.c) ---- */
int  gta2_view3d_fx_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const float view[16], float level_t, int reset);
int  gta2_view3d_fx_sprite(const v3d_fx_sprite_t *s);
void gta2_view3d_fx_engine(uint32_t car, int state, const float pos[3]);
int  gta2_view3d_fx_draw_vk(vkh_cmd_t *cmd, float d);
void gta2_view3d_fx_end_vk(vkh_cmd_t *cmd);

/* ---- cars (gta2_view3d_models_vk.c) ---- */
int  gta2_view3d_cars_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const float view[16], double game_t,
                               const v3d_dmap_t *map);
int  gta2_view3d_cars_draw_vk(vkh_cmd_t *cmd, const v3d_car_t *car);
int  gta2_view3d_cars_glass_vk(vkh_cmd_t *cmd, float d);
void gta2_view3d_cars_end_vk(vkh_cmd_t *cmd);
const g3c_cache_t *gta2_view3d_cars_cache(void);
vkh_tex_t *gta2_view3d_cars_texture_vk(vkh_cmd_t *cmd, uint32_t i);
const g3c_model_t *gta2_view3d_cars_weapon_model(const char *name);
int  gta2_view3d_cars_weapons_state(void);
int  gta2_view3d_cars_weapon_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const char *name, const float m[12],
                                const float shade[3], float alpha);
int  gta2_view3d_cars_shadow_textures(int idx[2]);
int  gta2_view3d_cars_water_texture(void);

/* ---- peds (gta2_view3d_models_vk.c) ---- */
int  gta2_view3d_peds_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, double game_t, uint64_t tick, int reset);
int  gta2_view3d_peds_draw_vk(vkh_cmd_t *cmd, const v3d_ped_t *p);
int  gta2_view3d_peds_seated_vk(vkh_cmd_t *cmd, const v3d_seated_t *p);
void gta2_view3d_peds_end(void);

/* ---- props (gta2_view3d_models_vk.c) ---- */
void gta2_view3d_props_draw_vk(vkh_cmd_t *cmd, const float eye[3], const void *u, size_t ulen, float far);
void gta2_view3d_props_draw_trans_vk(vkh_cmd_t *cmd, const void *u, size_t ulen);
int  gta2_view3d_props_objects_begin(const void *u, size_t ulen, const v3d_dmap_t *map);
int  gta2_view3d_props_object_vk(vkh_cmd_t *cmd, const v3d_obj_t *o);
int  gta2_view3d_props_signal_lamp_vk(vkh_cmd_t *cmd, const v3d_lamp_t *l, float out[3]);

#endif
