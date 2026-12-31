/* GTA III sky for GTA2's 3D view: the time cycle, the 2dfx lights and the rain
 * particles from the sky cache (tools/gta3_xbox_sky.py, g3sky v1; the formats
 * are documented in tools/gta3_xbox/cache.py), and the clock. Pure C, no GPU.
 * Colours are in the file's units (0..255); distances are in GTA III units
 * until g3s_fog_blocks scales them to GTA2 blocks. */
#ifndef GTA2_SKY_H
#define GTA2_SKY_H

#include <stddef.h>
#include <stdint.h>

#include "gta2_g3tex.h"
#include "gta2_view3d_map.h"                     /* v3d_dmap_t: the rain's cover */

struct tm;

enum { G3S_SUNNY, G3S_CLOUDY, G3S_RAINY, G3S_FOGGY, G3S_WEATHERS };
#define G3S_HOURS 24
#define G3S_COLS 40

/* the columns of a row (each colour is 3 floats, red first); the last 4 are the motion blur's R, G, B and A
 * (re3's CTimeCycle, Task 1's findings), unused */
enum {
    G3S_AMB = 0, G3S_DIR = 3, G3S_SKY_TOP = 6, G3S_SKY_BOT = 9, G3S_SUN_CORE = 12, G3S_SUN_CORONA = 15,
    G3S_SUN_SZ = 18, G3S_SPR_SZ = 19, G3S_SPR_BGHT = 20, G3S_SHDW = 21, G3S_LIGHT_SHD = 22, G3S_TREE_SHD = 23,
    G3S_FAR_CLP = 24, G3S_FOG_ST = 25, G3S_LIGHT_ON_GROUND = 26, G3S_LOW_CLOUDS = 27, G3S_TOP_CLOUD = 30,
    G3S_BOTTOM_CLOUD = 33, G3S_BLUR = 36
};

#define G3S_NAME 24
#define G3S_MAX_RAIN 5
#define G3S_MAX_RAIN_TEX 6

typedef struct { float c[G3S_COLS]; } g3s_row_t;

/* one 2dfx light, as lights.bin holds it (pos in the model's space) */
typedef struct {
    char model[G3S_NAME];
    float pos[3];
    uint8_t rgba[4];
    char corona[G3S_NAME], shadow[G3S_NAME];        /* texture names; "" for none */
    float corona_far, range, corona_size, shadow_size;
    uint32_t shadow_intensity, flash, flags;        /* flags: reserved, unread */
} g3s_light_t;

typedef struct {
    char name[G3S_NAME];
    float size, life;                               /* life in ms */
    char tex[G3S_MAX_RAIN_TEX][G3S_NAME];
    int ntex;
} g3s_rain_t;

typedef struct {
    char name[G3S_NAME];
    uint32_t first, count;                          /* in lights */
} g3s_model_lights_t;

typedef struct {
    char sha256[65];                                /* the disc image's, from index.txt */
    g3s_row_t rows[G3S_WEATHERS][G3S_HOURS];
    uint32_t nlights;
    g3s_light_t *lights;                            /* grouped by model, in file order within a model */
    uint32_t nmodels;
    g3s_model_lights_t *models;
    g3s_rain_t rain[G3S_MAX_RAIN];
    int nrain;
    g3t_set_t tex;
} g3s_cache_t;

/* 0 ok, -1 with the reason in why (why may be NULL or n 0). On -1 *c is empty
 * and nothing is left allocated. */
int g3s_open(g3s_cache_t *c, const char *dir, char *why, size_t n);
void g3s_close(g3s_cache_t *c);                     /* frees everything; safe twice */

/* The lights of a model: their count, *out their first; 0 (and *out NULL) when it has none. The name is matched in
 * any case, as GTA III matches its model names (the 2dfx says "Streetlamp1", the props' table "streetlamp1"). */
uint32_t g3s_lights(const g3s_cache_t *c, const char *model, const g3s_light_t **out);

/* The row at hour (taken modulo 24): row floor(h) and the next one by the
 * fraction, for weather from and for weather to, those two by mix (0 gives from). */
void g3s_mix(const g3s_cache_t *c, float hour, int from, int to, float mix, g3s_row_t *out);

/* The first hour in [12, 24], to the minute, at which the luminance
 * (0.299, 0.587, 0.114) of the sunny Amb + Dir is at most a times its value at 12:00.
 * 12 when a >= 1; 0 (midnight) when no hour is that dark. */
float g3s_hour_level(const g3s_cache_t *c, float a);
/* start + game_s / 60 modulo 24: one game minute per game second, GTA III's rate. */
float g3s_hour_run(float start, double game_s);
/* The Mac's local time as an hour. */
float g3s_hour_mac(const struct tm *t);
/* "<0..24>,<sunny|cloudy|rain|fog>": 0, or -1 for anything else (outputs untouched). */
int g3s_parse_env(const char *s, float *hour, int *weather);
/* FogSt and FarClp of a row in GTA2 blocks. */
void g3s_fog_blocks(const g3s_row_t *r, float out[2]);

/* The scene light (gta2_light_ambient(), d3ddll's [0xE10838] / 255) of every story city, wil, ste and bil, with the
 * game's lighting on, its default, read at the world's end (Task 1's findings, "the scene light"). */
#define G3S_DAY_SCENE 0.30f
/* The game's light a = scene / G3S_DAY_SCENE clamped to [0, 1]; 1 for NaN. 1 means "the game draws its normal day"
 * (the lighting off gives a scene of 1.00, so 1 too). The hour source h1 and the tone take a, never the raw scene. */
float g3s_game_light(float scene);
/* The city's tone E, the light the hour takes away beyond what the game already took (the spec's "a regra da
 * diferença"): per channel T = (Amb + Dir) of now over (Amb + Dir) of the cache's sunny 12:00, and E = min(1, T / a),
 * a the game's light (g3s_game_light of the scene light at the world's end, never the raw scene light). So a city
 * GTA2 already darkens is not darkened twice, and nothing is made brighter than the game made it. E is (1, 1, 1) with
 * level_source (h1: the hour was chosen from a, so the game made the light), with a <= 0 or NaN, and with no cache or
 * no row (the classic sky). Returns 1 when some channel's T is over a, the "hour brighter than the city" case, else 0;
 * 0 too with level_source, no cache or no row. A channel whose midday is 0 keeps 1. */
int g3s_tone(const g3s_cache_t *c, const g3s_row_t *now, float a, int level_source, float out[3]);
/* The dark shadows' strength: now's Shdw / 255 clamped to [0, 1] (150 at sunny midday), classic when now is NULL
 * (the classic sky: gta2_view3d_shadow.h's V3D_SHADOW_STRENGTH, as before the GTA III sky). */
float g3s_shadow_strength(const g3s_row_t *now, float classic);
/* Weather w's weight in a mix of from and to: 1 - mix for from, plus mix for to (both when from == to). */
float g3s_weight(int from, int to, float mix, int w);

/* The NDC y of the horizon straight ahead: the point 1000 blocks along fwd from eye, its z put back to the eye's,
 * through vp (column-major, Metal clip space). A camera looking straight down or up (fwd with no x, y), or a point
 * behind the eye, puts the horizon off the screen: 1e6 looking down (above), -1e6 looking up (below); a NaN in vp, eye or fwd is 1e6
 * (only SkyBot). */
float v3d_sky_horizon_ndc(const float vp[16], const float eye[3], const float fwd[3]);
/* re3's gradient band (CClouds::RenderBackground): from the horizon up half the screen's height, NDC 1.0. */
#define V3D_SKY_BAND 1.0f
/* SkyBot (0) to SkyTop (1) at NDC y: saturate((y - horizon) / V3D_SKY_BAND). The horizon above the screen gives 0
 * everywhere: only SkyBot shows. */
float v3d_sky_grad(float y, float horizon);

/* The sun, moon, clouds and stars (gta2_view3d_sky.m), all by eye except where a line says re3 (Clouds.cpp), each with its reason. */
/* How far the sun, moon, clouds and stars stand from the eye, in blocks: inside the far plane (200), outside the city's fog. */
#define V3D_SKY_DIST 150.0f
/* The sun's half side in blocks per unit of the row's SunSz: SunSz is about 10 to 30 in the time cycle, so the core is a
 * few degrees across at V3D_SKY_DIST, a sun a player can see, not the 0.5 degrees of the real one. */
#define V3D_SUN_SCALE 0.25f
/* The sun's wide corona is this many times its core's size. */
#define V3D_SUN_CORONA_X 3.0f
/* The moon's elevation in degrees, at the sun's azimuth turned half a circle: GTA2's camera looks 18 to 20 degrees
 * down, so the sky it sees is the first few tens of degrees over the horizon, and a moon any higher would never show. */
#define V3D_MOON_ELEV 14.0f
/* The moon's half side in blocks: about 7 degrees across, a little bigger than the sun's core by day. */
#define V3D_MOON_SIZE 9.0f
/* The ring of clouds: this many quads at V3D_SKY_DIST, 30 degrees apart, 4 to 10 degrees up. */
#define V3D_CLOUDS 12
/* A low cloud's half sides in blocks at V3D_SKY_DIST: re3's low cloud is a sprite of half sides 320 by 40 GTA III units
 * at 800 to 900 units away (CClouds::Render), about 21 by 2.7 degrees; at V3D_SKY_DIST that is 58 by 7.5 blocks. */
#define V3D_CLOUD_HALF_W 58.0f
#define V3D_CLOUD_HALF_H 7.5f

/* How GTA III blends a sky sprite's texture (re3's CClouds::Render, the moon, stars and sun in CCoronas): */
enum { G3S_BLEND_NONE, G3S_BLEND_ADD, G3S_BLEND_ALPHA };
/* G3S_BLEND_ADD (ONE, ONE) for corona, coronastar, coronamoon, cloud1, cloud2, cloud3 and cloudhilit: their textures
 * have no alpha and are black where there is nothing, so they can only be added (drawn over the sky with alpha, the
 * black of a low cloud's quad darkens it, a grey-black box); G3S_BLEND_ALPHA (SRCALPHA, INVSRCALPHA) for cloudmasked,
 * the fluffy clouds' white with alpha; G3S_BLEND_NONE for anything else or NULL. Any case. */
int g3s_sky_blend(const char *texture);
/* The low clouds' colour, added over the sky (re3's CClouds::Render): LowClouds / 255 x (1 - max(foggy, cover)), each
 * clamped to 0..1, foggy the FOGGY weight and cover the CLOUDY plus RAINY weights (a NaN counts 0); 0 when r is NULL. */
void g3s_low_clouds(const g3s_row_t *r, float foggy, float cover, float rgb[3]);

/* The sun's direction, a unit vector: its horizontal part along the cars' fixed sun (-0.4, -0.3) normalized, its
 * elevation 90 degrees x sin(pi (hour - 6) / 12), positive from 6:00 to 18:00 (the hour is taken modulo 24). */
void g3s_sun_dir(float hour, float out[3]);
/* The moon's and the stars' brightness, 0..1 (re3's CClouds::Render; the cloud cover is our reading of it): the
 * moon 1 - |hour - 3| / 3 from 0:00 to 6:00, else 0; the stars 1 from 23:00 to 4:59, fading in through 22:00-23:00 and
 * out through 5:00-6:00, else 0. Both times 1 - max(foggy, cover), foggy the FOGGY weight, cover the CLOUDY plus RAINY
 * weights. moon and stars may not be NULL. */
void g3s_night_sky(float hour, float foggy, float cover, float *moon, float *stars);

/* ---- the night: the 2dfx lamps' coronas and pools (Task 6; re3's Coronas.cpp and CEntity::ProcessLightsForEntity,
 * Task 1's findings) ---- */
/* GTA III's night: whole game hours from 19:00 to 6:59, no fade. */
#define G3S_NIGHT_FROM 19
#define G3S_NIGHT_TO 7
/* 1 when hour (taken modulo 24) is >= G3S_NIGHT_FROM or < G3S_NIGHT_TO, else 0 (0 for NaN). */
int g3s_night(float hour);
/* 1 when a 2dfx light of this flash type is lit, 0 when it is off (a flickering-off light is off). ms is the screen
 * clock, index the light's place within its model, seed the object's byte (g3s_seed), wet the rainy weight of the mix
 * (our stand-in for GTA III's wet roads, which build up while it rains); "night" is g3s_night(hour):
 *   0 on; 1 night; 2 flicker; 3 flicker when night or wet > 0.5;
 *   4 / 5 flash1 / at night: on while (ms + 128 index) & 0x200; 6 / 7 flash2: (ms + 256 index) & 0x400;
 *   8 / 9 flash3: (ms + 512 index) & 0x800; 10 / 11 random flicker / at night: on when seed > 16, else flicker with
 *   seed x 8; 12 the traffic light's own code (g3s_signal_corona, Task 7): 0 here; 13, 14 (the lift bridge's flashes, which GTA2 never
 *   has) and anything else: 0.
 * The flicker: on when (ms ^ s) & 0x60 or ((ms >> 11) ^ s) & 3 is not 0, s the seed (or the seed x 8). */
int g3s_lamp_on(uint32_t flash, float hour, float wet, uint32_t ms, uint32_t index, uint8_t seed);
/* The highest flash type the table knows (the bridge's 14); a light above it is "unknown" for the check line. */
#define G3S_FLASH_KNOWN 14
/* An object's fixed byte from its place in blocks (GTA III's per-entity random byte is not available here, and the
 * game's random numbers are never used): ((lrintf(x 16) 73856093) ^ (lrintf(y 16) 19349663)) >> 24, in 32 bits. */
uint8_t g3s_seed(float x, float y);
/* A 2dfx corona's fade with its distance d from the eye: saturate(2 - 2 d / far), full to half the far clip, then down
 * to 0 at it; 0 for far <= 0 (or NaN). Both in blocks. */
float g3s_corona_fade(float d, float far);
/* re3's corona growth in fog: 1 + foggy x min(d / 0.1888, 40) / 40, d the corona's distance from the eye in blocks
 * (converted back to GTA III units), foggy the FOGGY weight. */
float g3s_corona_fog_scale(float foggy, float d);
/* A 2dfx light's pool on the ground: intensity / 255 x SprBght, clamped to 0..1 (re3); 0 when r is NULL. */
float g3s_pool_alpha(uint32_t intensity, const g3s_row_t *r);

/* ---- the traffic lights' glow (Task 7; re3's CTrafficLights::DisplayActualLight, Task 1's findings) ---- */
/* The lit lamp's corona: lamp is the props' G3O_LAMP_* (0 top, red (1, 0, 0); 1 middle, amber (1, 128/255, 0); 2 bottom,
 * green (0, 1, 0)), rgb that colour times SprBght times 0.7 (re3), *size the half side 1.75 x SprSz x 0.1888 blocks.
 * 0, or -1 for any other lamp or a NULL row or output, leaving the outputs untouched. */
int g3s_signal_corona(int lamp, const g3s_row_t *r, float rgb[3], float *size);
/* The corona's far clip, 50 GTA III units in blocks, and the half side of the light on the ground under the lens, 8. */
#define G3S_SIGNAL_FAR (50.0f * 0.1888f)
#define G3S_SIGNAL_POOL_HALF (8.0f * 0.1888f)
/* The light on the ground under the lens: the row's LightOnGround / 8 clamped to 0..1 (re3's LightOnGround, 8 its full
 * strength); 0 when r is NULL. */
float g3s_signal_pool(const g3s_row_t *r);

/* ---- the weather: the rain's cover and the change between weathers (Task 8) ---- */
/* 1 when a block of the column under (x, y) that lies wholly above z (its level k >= z, so its bottom is at or over
 * z) has a lid: a roof, a bridge or a tunnel's ceiling over the point. The lid the point stands on (its block's top at
 * z, k = z - 1) never covers it. A lid is a lid word whose tile is neither 0 (none) nor 1023 (the dummy), as the map's
 * faces count one. 0 for an open column, a point off the map, a NaN z or no map. */
int g3s_covered(const v3d_dmap_t *m, float x, float y, float z);
/* The ground of the column under (x, y) below z: the top of the highest block lying wholly under z (its level k with
 * k + 1 <= z) that has a lid (as g3s_covered counts one) or a solid ground type (road, pavement or field). A slope
 * (codes 1-44) gives its own height at (x, y) (v3d_slope, the map's formula); any other block its top, k + 1. 0 for an
 * open column, a point off the map, a NaN z or no map. At most 8 block lookups, nothing allocated. */
float g3s_ground_z(const v3d_dmap_t *m, float x, float y, float z);
/* The blend between two weathers, in game seconds: GTA III's (re3 Weather.cpp, CWeather::Update; Clock.cpp). A change
 * mixes over one game hour (the minutes / 60), and the clock runs 1000 ms a game minute: 60 s of the running game. */
#define V3D_WEATHER_BLEND_S 60.0f
/* min(1, mix + max(dt, 0) / V3D_WEATHER_BLEND_S); a NaN dt adds nothing. */
float g3s_weather_step(float mix, float dt);
/* The menu asks for weather want. When want is already *to, nothing changes. Otherwise *from becomes whichever of *from
 * and *to weighs more in the mix (*to when *mix >= 0.5), *to becomes want and *mix 0: a change in the middle of a blend
 * jumps by at most half a blend. GTA III mixes only two weathers; this rule is ours. */
void g3s_weather_change(int *from, int *to, float *mix, int want);

/* The rain's places (gta2_view3d_rain.m). r01 (0..1) laid on the world's lattice of period 2 x half and put into
 * [c - half, c + half): a point keeps its world place as the box's centre c moves, until it leaves the box, and comes
 * in again at its other side. c itself for half <= 0 or anything NaN. */
float g3s_rain_wrap(float r01, float c, float half);
/* The rain's LCG (Numerical Recipes' 1664525, 1013904223), our own: one step of *s, its top 24 bits as [0, 1). */
float g3s_rain_rand(uint32_t *s);
/* The state a drop or splash starts a life from: seed, its index and its life's number (the lives since game time 0)
 * mixed, then stepped three times. The same three give the same state. */
uint32_t g3s_rain_seed(uint32_t seed, uint32_t index, int64_t life);

#endif
