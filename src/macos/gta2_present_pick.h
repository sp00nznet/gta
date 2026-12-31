#ifndef GTA2_PRESENT_PICK_H
#define GTA2_PRESENT_PICK_H

/* Which flipped frame the presenter draws (d3d_metal.m's hle_metal_frame,
 * src/macos/hle-patches/d3d_metal-present.patch): the newest, or the one
 * flipped before it. The presenter draws (paced) on each flip, and on a
 * repaint when the game has not flipped for a while.
 *
 * wait_latest (30 frames a second): always the newest, waited for.
 * Otherwise (60 and 120, where a frame is 16 or 8 ms and waiting for the
 * newest would hold the CPU and the GPU in turn) a steady frame of latency:
 * on a flip, the frame flipped before it, so each flip's frame is drawn
 * once, in order, one flip late; on a repaint (no new frame) the newest,
 * waited for, so a paused game shows its last frame.
 *
 * It used to be "the one before while the newest is still on the GPU, else
 * the newest". Which of the two was ready changed from flip to flip: after a
 * flip whose newest was ready (drawn at once) the next flip's newest was not,
 * so the frame before, already drawn, was drawn again, and the one between
 * was never drawn. At 120 frames a second one frame in five to fifteen was
 * shown twice (GTA2_FRAME_DUMP, a drive), most of them blended frames
 * between ticks: the world stood for a frame, then jumped two.
 *
 * flip: this draw is a flip's (hle_dd_flipping). prev_ok: the flip just
 * before the newest was made on the GPU too, at the newest's size, and is
 * still held (d3d_metal.m keeps it out of reuse, also when the presenter lost
 * its frame in between: a download of the front marks it written, which
 * used to drop the frame of latency at the next flip and draw a frame
 * twice). Returns 1: draw the one before. */
static inline int gta2_present_pick_prev(int wait_latest, int flip, int prev_ok) {
    return !wait_latest && flip && prev_ok;
}
#endif
