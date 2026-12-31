/*
 * vkh_ring_test.c - GTA2 on Android (docs/android.md): vkh_transient's ring
 * against a mock timeline, on the Mac (tools/android/host_tests.sh).
 *
 * vkh.c is included whole, with every Vulkan entry point a mock or NULL, so
 * the helper's own vkh_cmd_begin, vkh_commit, vkh_poll and vkh_transient run.
 * The mock GPU finishes command buffers when the test says so; the helper
 * only learns of it through vkGetSemaphoreCounterValue (counted: each is a
 * kernel call on the tablet) or vkWaitSemaphores.
 *
 *   1. Allocations that fit against the done value already seen ask the
 *      timeline nothing.
 *   2. The wrap onto data of a command buffer the GPU has finished, while the
 *      helper's done value still says it runs: one query, no wait, the
 *      ring's start reused.
 *   3. The same wrap with the GPU not done: one query, one wait, then reused.
 *   4. Random begins, allocations, commits, GPU progress and polls: no
 *      allocation ever overlaps data of a command buffer still open or not
 *      done on the (mock) GPU, and the helper asks the timeline only when the
 *      allocation would not fit against its cached value.
 */
#include "../../src/android/vk/vkh.c"

#define VKH_DEFINE(name) PFN_##name name;
VKH_GLOBAL_FUNCS(VKH_DEFINE)
VKH_INSTANCE_FUNCS(VKH_DEFINE)
VKH_DEVICE_FUNCS(VKH_DEFINE)
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
PFN_vkEnumerateInstanceVersion vkEnumerateInstanceVersion;
int vkh_load(char *why, size_t n) { (void)why, (void)n; return -1; }
void vkh_unload(void) {}
int vkh_load_instance(VkInstance i) { (void)i; return -1; }
int vkh_load_device(VkDevice d) { (void)d; return -1; }
const char *vkh_load_missing(void) { return "mock"; }

static uint64_t gpu_done;                       /* the mock GPU's timeline */
static unsigned queries, waits;
static int fails;

#define CHECK(cond, ...) do { if (!(cond)) { fprintf(stderr, "vkh ring: FAIL line %d: ", __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)

static VkResult VKAPI_CALL m_counter(VkDevice d, VkSemaphore s, uint64_t *v) { (void)d, (void)s; queries++; *v = gpu_done; return VK_SUCCESS; }
static VkResult VKAPI_CALL m_wait(VkDevice d, const VkSemaphoreWaitInfo *wi, uint64_t t)
{
    (void)d, (void)t;
    waits++;
    if (wi->pValues[0] > gpu_done) gpu_done = wi->pValues[0];   /* the GPU gets there */
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL m_alloc_cb(VkDevice d, const VkCommandBufferAllocateInfo *ai, VkCommandBuffer *cb)
{
    (void)d;
    static uintptr_t next = 0x1000;
    for (uint32_t i = 0; i < ai->commandBufferCount; i++) cb[i] = (VkCommandBuffer)(next += 0x10);
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL m_begin(VkCommandBuffer cb, const VkCommandBufferBeginInfo *bi) { (void)cb, (void)bi; return VK_SUCCESS; }
static VkResult VKAPI_CALL m_end(VkCommandBuffer cb) { (void)cb; return VK_SUCCESS; }
static VkResult VKAPI_CALL m_reset(VkCommandBuffer cb, VkCommandBufferResetFlags f) { (void)cb, (void)f; return VK_SUCCESS; }
static VkResult VKAPI_CALL m_submit(VkQueue q, uint32_t n, const VkSubmitInfo2 *si, VkFence f) { (void)q, (void)n, (void)si, (void)f; return VK_SUCCESS; }
static void VKAPI_CALL m_barrier(VkCommandBuffer cb, const VkDependencyInfo *di) { (void)cb, (void)di; }
/* An allocation that does not fit the ring: a buffer of its own, refused here (the test keeps out of that case). */
static VkResult VKAPI_CALL m_create_buf(VkDevice d, const VkBufferCreateInfo *ci, const VkAllocationCallbacks *a, VkBuffer *b)
{ (void)d, (void)ci, (void)a, (void)b; return VK_ERROR_OUT_OF_DEVICE_MEMORY; }

/* What each command buffer took, in ring offsets (the 64-bit ones, before the modulo). */
#define MAXR 4096
static struct { vkh_cmd_t *c; uint64_t lo, hi, value; int live; } took[MAXR];
static int ntook;

static void setup(void)
{
    g.up = 1;
    g.timeline = (VkSemaphore)(uintptr_t)0x5E3A;
    static vkh_buf_t ring;
    ring.buf = (VkBuffer)(uintptr_t)0xB0F;
    g.ring.buf = &ring;
    g.ring.map = malloc(VKH_RING_BYTES);
    g.ring.head = 0;
    vkGetSemaphoreCounterValue = m_counter;
    vkWaitSemaphores = m_wait;
    vkAllocateCommandBuffers = m_alloc_cb;
    vkBeginCommandBuffer = m_begin;
    vkEndCommandBuffer = m_end;
    vkResetCommandBuffer = m_reset;
    vkQueueSubmit2 = m_submit;
    vkCmdPipelineBarrier2 = m_barrier;
    vkCreateBuffer = m_create_buf;
}

/* Take n bytes for c and record where; the 64-bit position is recovered from the head. */
static uint64_t take(vkh_cmd_t *c, size_t n, size_t align)
{
    VkBuffer b;
    VkDeviceSize off;
    uint8_t *p = vkh_transient(c, n, align, &b, &off);
    CHECK(p != NULL, "no ring memory for %zu bytes", n);
    if (!p) return UINT64_MAX;
    CHECK(b == (VkBuffer)(uintptr_t)0xB0F && p == g.ring.map + off, "not the ring's memory");
    uint64_t hi = g.ring.head, lo = hi - n;
    CHECK(lo % VKH_RING_BYTES == off, "offset %llu, head says %llu", (unsigned long long)off,
          (unsigned long long)(lo % VKH_RING_BYTES));
    /* The new bytes overlap nothing still open or still read by the GPU. */
    for (int i = 0; i < ntook; i++) {
        if (!took[i].live || took[i].c == c) continue;
        int gpu_reads = took[i].value == 0 || took[i].value > gpu_done;
        if (!gpu_reads) continue;
        uint64_t a = took[i].lo % VKH_RING_BYTES, z = a + (took[i].hi - took[i].lo);
        uint64_t x = off, y = off + n;
        CHECK(y <= a || x >= z, "[%llu, %llu) overlaps a command buffer's [%llu, %llu), value %llu, GPU at %llu",
              (unsigned long long)x, (unsigned long long)y, (unsigned long long)a, (unsigned long long)z,
              (unsigned long long)took[i].value, (unsigned long long)gpu_done);
    }
    if (ntook < MAXR) took[ntook++] = (__typeof__(took[0])){ c, lo, hi, 0, 1 };
    return off;
}

static void commit(vkh_cmd_t *c)
{
    vkh_commit(c);
    for (int i = 0; i < ntook; i++) if (took[i].c == c && took[i].live && !took[i].value) took[i].value = c->value;
}

/* What vkh_poll forgets: entries of command buffers seen done. */
static void forget_done(void)
{
    for (int i = 0; i < ntook; i++)
        if (took[i].live && took[i].value && took[i].value <= g.done_value) took[i].live = 0;
    int k = 0;
    for (int i = 0; i < ntook; i++) if (took[i].live) took[k++] = took[i];
    ntook = k;
}

static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }

int main(void)
{
    setup();
    const uint64_t R = VKH_RING_BYTES;

    /* 1. A fresh ring: nothing in flight, nothing to ask. */
    vkh_cmd_t *a = vkh_cmd_begin();
    unsigned q0 = queries;
    for (int i = 0; i < 1000; i++) take(a, 256, 256);
    CHECK(queries == q0, "1: %u timeline queries for 1000 allocations that fit", queries - q0);
    commit(a);                                   /* value 1, ring [0, 256000) */

    /* 2. Fill to near the end behind a; a is done on the GPU, the helper has not seen it. */
    vkh_cmd_t *b = vkh_cmd_begin();
    q0 = queries;
    take(b, R - 256000 - 4096, 16);              /* up to 4096 before the end */
    CHECK(queries == q0, "2: %u queries while the ring had room", queries - q0);
    commit(b);                                   /* value 2 */
    gpu_done = 1;                                /* a finished, unseen */
    CHECK(g.done_value == 0, "2: the helper already knew");
    vkh_cmd_t *c = vkh_cmd_begin();
    q0 = queries;
    unsigned w0 = waits;
    uint64_t off = take(c, 8192, 16);            /* does not fit before the end: wraps onto a's bytes */
    CHECK(off == 0, "2: the wrap went to %llu, not the ring's start", (unsigned long long)off);
    CHECK(queries - q0 == 1 && waits == w0, "2: %u queries, %u waits (want 1, 0)", queries - q0, waits - w0);
    q0 = queries;
    for (int i = 0; i < 100; i++) take(c, 1024, 16);   /* inside a's old bytes, now known done */
    CHECK(queries == q0, "2: %u queries after the refresh", queries - q0);
    commit(c);                                   /* value 3 */
    vkh_poll();
    forget_done();

    /* 3. The wrap onto b's bytes with the GPU not done with b: a query, then a wait for b. */
    vkh_cmd_t *d = vkh_cmd_begin();
    take(d, 256000 - (size_t)(g.ring.head % R), 16);   /* d fills a's old room, up to b's bytes */
    commit(d);                                   /* value 4 */
    vkh_cmd_t *e = vkh_cmd_begin();
    q0 = queries, w0 = waits;
    take(e, 8192, 16);                           /* b's bytes, GPU at 1 */
    CHECK(queries - q0 >= 1 && waits - w0 == 1, "3: %u queries, %u waits (want >= 1, 1)", queries - q0, waits - w0);
    CHECK(gpu_done >= 2, "3: the wait did not reach b");
    commit(e);
    vkh_poll();
    forget_done();

    /* 4. Random: begins, allocations of every size and alignment, commits, GPU progress, polls. */
    unsigned allocs = 0, q_start = queries;
    vkh_cmd_t *open[3] = { 0 };
    int nopen = 0;
    for (int step = 0; step < 200000; step++) {
        uint32_t r = rnd() % 100;
        if (nopen == 0 || (r < 3 && nopen < 3)) {
            open[nopen++] = vkh_cmd_begin();
        } else if (r < 8) {
            commit(open[0]);                     /* in begin order */
            for (int i = 1; i < nopen; i++) open[i - 1] = open[i];
            nopen--;
        } else if (r < 14) {
            if (gpu_done < g.last_value) gpu_done += 1 + rnd() % (unsigned)(g.last_value - gpu_done);
        } else if (r < 16) {
            vkh_poll();
            forget_done();
        } else {
            vkh_cmd_t *t = open[nopen - 1];      /* the newest open one */
            size_t n = 1 + rnd() % ((rnd() & 7) ? 4096 : 262144);
            size_t align = (size_t)4 << (rnd() % 7);
            /* Would it fit against the helper's cached value? Then it must not ask. */
            uint64_t pos = (g.ring.head + align - 1) & ~(uint64_t)(align - 1), lo;
            if (pos % R + n > R) pos = (pos / R + 1) * R;
            vkh_cmd_t *oldest;
            int fits_cached = !ring_low(&lo, &oldest) || pos + n - lo <= R;
            /* Keep out of the own-buffer case: the open command buffers' bytes in the way. */
            uint64_t open_lo = UINT64_MAX;
            for (int i = 0; i < g.nopen_list; i++) if (g.open_list[i]->ring_lo < open_lo) open_lo = g.open_list[i]->ring_lo;
            if (open_lo != UINT64_MAX && pos + n - open_lo > R) {
                commit(open[0]);
                for (int i = 1; i < nopen; i++) open[i - 1] = open[i];
                nopen--;
                continue;
            }
            unsigned qb = queries;
            take(t, n, align);
            allocs++;
            if (fits_cached) CHECK(queries == qb, "4: step %d asked the timeline for an allocation that fit", step);
            if (fails > 20) break;
        }
    }
    printf("vkh ring: 4. %u random allocations, %u timeline queries (the old helper: one each)\n", allocs, queries - q_start);
    CHECK(allocs > 50000, "4: only %u allocations", allocs);
    CHECK(queries - q_start < allocs / 4, "4: %u queries for %u allocations", queries - q_start, allocs);
    if (fails) {
        fprintf(stderr, "vkh ring: %d failures\n", fails);
        return 1;
    }
    printf("vkh ring: ok\n");
    return 0;
}
