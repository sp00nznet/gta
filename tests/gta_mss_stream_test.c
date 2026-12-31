/* Real Miles guest ABI + real WAV decoder/mixer, synthetic files only.
 * Built by tools/test_gta_mss_stream.py, independently of the GTA2 CMake block. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "win32hle.h"
#include "host.h"
#include "gta_mixer.h"

extern const win32hle_shim gta_mss_shims[];
const recomp_dispatch_entry_t recomp_dispatch_table[1];
const uint32_t recomp_dispatch_count = 0;
static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static uint32_t call(const char *name, int n, uint32_t *args) {
    uint32_t address = hle_resolve(name);
    CHECK(address != 0);
    return hle_call_guest(address, n, args);
}
static uint32_t open_stream(const char *path) {
    uint32_t args[] = {0x44494700u, path ? hle_guest_strdup(path) : 0, 0};
    return call("_AIL_open_stream@12", 3, args);
}
static void close_stream(uint32_t stream) { call("_AIL_close_stream@4", 1, &stream); }

int main(int argc, char **argv) {
    if (argc != 2 || chdir(argv[1])) return 2;
    recomp_host_init();
    win32hle_register(gta_mss_shims);
    hle_set_drive('C', argv[1]);
    for (int i = 0; i < 12; i++) CHECK(open_stream("C:\\missing.wav") == 0);
    CHECK(open_stream(NULL) == 0);
    CHECK(open_stream("C:\\invalid.wav") == 0);
    CHECK(open_stream("C:\\unsupported.wav") == 0);

    uint32_t streams[4];
    for (int i = 0; i < 4; i++) {
        streams[i] = open_stream("C:\\valid.wav");
        CHECK(streams[i] == (uint32_t)(i + 1));
        uint32_t *rate = hle_alloc(4), *format = hle_alloc(4), *length = hle_alloc(4);
        uint32_t info[] = {streams[i], hle_va(rate), hle_va(format), hle_va(length), 0};
        call("_AIL_stream_info@20", 5, info);
        CHECK(*rate == 88200 && *format == 3 && *length == 8);
        CHECK(call("_AIL_stream_status@4", 1, &streams[i]) == 8); /* stopped */
    }
    CHECK(open_stream("C:\\valid.wav") == 0); /* real capacity */
    for (int i = 0; i < 4; i++) close_stream(streams[i]);
    close_stream(0);

    /* Exhaust actual mixer resources, then recover. Failed opens must free
     * decoded PCM and must not leave a stale active stream behind. */
    int voices[MIXER_VOICES];
    for (int i = 0; i < MIXER_VOICES; i++) { voices[i] = mixer_voice_alloc(); CHECK(voices[i] >= 0); }
    for (int i = 0; i < 8; i++) CHECK(open_stream("C:\\valid.wav") == 0);
    for (int i = 0; i < MIXER_VOICES; i++) mixer_voice_free(voices[i]);
    uint32_t recovered = open_stream("C:\\valid.wav");
    CHECK(recovered == 1);
    close_stream(recovered);
    printf("Miles open_stream guest ABI: %s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
