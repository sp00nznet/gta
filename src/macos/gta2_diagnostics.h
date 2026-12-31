#ifndef GTA2_DIAGNOSTICS_H
#define GTA2_DIAGNOSTICS_H
#include <stdint.h>
/* Optional read-only, once-per-second observations of this GTA2 build.
 * Not a replay or a claim that a key script achieved its intended action. */
int gta2_diagnostics_start(uint16_t (*read_host_keys)(void));
void gta2_diagnostics_pump(uint32_t now);
#endif
