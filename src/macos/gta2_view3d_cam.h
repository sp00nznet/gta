/*
 * gta2_view3d_cam.h - GTA2 in 3D: the chase camera.
 *
 * Pure C and libm, no map library and no Metal. World units are blocks, x east,
 * y south, z up (a left-handed frame). Heading is in radians, 0 = north (-y),
 * growing clockwise seen from above, so pi/2 faces east (+x). The camera
 * follows a target behind and above it, smoothed by real time; the map's
 * collision comes in through a callback the caller adapts (v3d_solid).
 */
#ifndef GTA2_VIEW3D_CAM_H
#define GTA2_VIEW3D_CAM_H

#include <stdint.h>

typedef struct { float x, y, z, heading, speed; int in_car; } v3d_target_t;   /* blocks; speed in blocks/s */
/* Zero-initialize (memset or = {0}) before the first update. */
typedef struct {
    float eye[3], look[3];
    float yaw;          /* the smoothed heading the camera sits behind */
    int   have;         /* 0 until the first update, which snaps */
    float tgt[3];       /* the target of the last update, for the snap test */
    /* GTA III's camera (v3d_cam_update_gta3); all zero-initialisable. */
    float base;         /* the tether's or the chase's yaw, before the orbit and the look */
    float orbit, orbit0, idle;   /* the car's player turn; its value when the spring-back began; seconds since the last turn input */
    float pitch;        /* radians above level, 0..60 degrees */
    float tether[2];    /* the on-foot rope's eye, x and y */
    int   gta3;         /* 0: the next GTA III update starts from the camera as it is */
    int   lookmode;     /* the V3D_LOOK_* shown by the last GTA III update, to place the camera at once on a change */
} v3d_cam_t;
typedef int (*v3d_solid_fn)(void *ctx, float x, float y, float z);

/* Returns 1 when it snapped (the first update, or a jump of 3 blocks or more:
 * respawn, teleport, a new target), else 0. With dt <= 0 (the game time
 * stands: paused, the quit prompt) and no jump the eye, look and yaw hold
 * where they are, only the collision run. The collision ray runs
 * from a pivot at head height (1 block) over the target, and the eye never
 * goes under it: a wall right behind brings the eye in over the target,
 * looking down at it, not down to its feet. */
int   v3d_cam_update(v3d_cam_t *c, const v3d_target_t *t, double dt_s, v3d_solid_fn solid, void *ctx);
enum { V3D_LOOK_NONE, V3D_LOOK_LEFT, V3D_LOOK_RIGHT, V3D_LOOK_BEHIND };
typedef struct {
    float d_yaw, d_pitch;  /* radians to add now (mouse, right stick): + turns the view right (clockwise from above), + looks further down */
    int   look;            /* V3D_LOOK_*, while held */
    int   centre;          /* 1: pressed since the last update */
    int   dist;            /* 0 near, 1 middle, 2 far */
    int   set_yaw;         /* 1: put the on-foot camera at `yaw` (host-camyaw) */
    float yaw;
} v3d_cam_in_t;
/* GTA III's camera: on foot a tether (a rope of the distance, nothing chases the
 * heading), in a car a chase with the player's turn that springs back after
 * 1.5 s. Same snap and dt <= 0 rules as v3d_cam_update, which stays as it is;
 * the caller sets c->gta3 = 0 whenever it uses that one. After it c->yaw is,
 * on foot or with the boom shortened by a wall, the boom's own heading (the
 * smoothed look - eye can point backwards there); otherwise the heading of the
 * shown look - eye, horizontally. Returns 1 on a snap. */
int   v3d_cam_update_gta3(v3d_cam_t *c, const v3d_target_t *t, const v3d_cam_in_t *in, double dt_s, v3d_solid_fn solid, void *ctx);
/* Column-major, for Metal: clip x right, y up, z in 0..1 (near 0.05, far 200 blocks). */
void  v3d_cam_matrices(const v3d_cam_t *c, float aspect, float fovy_deg, float view[16], float proj[16]);
/* The game's Ang16 (1440 to a turn, 0 facing south, 360 east, 720 north: it
 * faces (sin a, +cos a)) to the heading above, pi - a, in [0, 2pi): Ang16 0 is
 * pi, 360 pi/2, 720 0, 1080 3pi/2. Used for the ped's [ped+0x168]+0x40 and a
 * sprite's +0x00 (a car's). */
float v3d_heading_of_ang16(uint16_t a);
/* The inverse, for any real heading: (720 - round(h * 1440 / 2pi)) mod 1440. */
uint16_t v3d_ang16_of_heading(float h);

#endif
