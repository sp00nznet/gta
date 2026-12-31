/*
 * gta1_text.h - GTA1's HUD letters drawn anew in HD (gta1_text.m).
 */
#ifndef GTA1_TEXT_H
#define GTA1_TEXT_H
#include <stdint.h>

/* F10's HUD text: 0 the game's letters, 1 drawn anew in HD. */
void gta1_text_set(int on);
int gta1_text_on(void);
/* The HUD begins (main.c, at the top of sub_00483390): the glyphs recorded
 * from here on are this frame's. */
void gta1_text_begin(void);
/* This frame's glyphs over `page` (row 0's address in memory), w x h: their
 * count, 0 when off or none. Each one's cell: x, y its top left texel in the
 * frame, w x h texels, the columns cl on the left and cr on the right that
 * were not drawn (clipped). */
int gta1_text_count(const void *page, int w, int h);
void gta1_text_cell(int i, int *x, int *y, int *w, int *h, int *cl, int *cr);
/* The frame (an id<MTLTexture>, B5G6R5, the page as uploaded) with each
 * glyph's pixels put back as they were before it, the last drawn first. */
void gta1_text_unpaint(void *frame);
/* The glyphs drawn anew into `target` (an id<MTLTexture>, BGRA8), each into
 * out[4 * i ..]: x0, y0, x1, y1 of its whole cell in the target's pixels. */
int gta1_text_draw(void *cmdbuf, void *target, const float *out);
void gta1_text_report(void);

/* The front end's (the menus at 640x480, 16-bit): the glyphs drawn since the
 * frame taken before, those still in this frame (`page`, w x h, pitch bytes
 * a row) as drawn. Returns how many there are (cells as gta1_text_cell's, now
 * of these), 0 when off or none; unpaint and draw then use these. */
int gta1_text_fe_count(const void *page, int w, int h, int pitch);
/* The pixels each of them changed put back in px (a copy of the frame,
 * pitch_px pixels a row), the last drawn first. Returns how many will be
 * drawn anew; device is the id<MTLDevice> their letters are made on. */
int gta1_text_fe_unpaint(void *device, uint16_t *px, int pitch_px);
/* The front end's list made the one gta1_text_cell and gta1_text_draw use;
 * its length. */
int gta1_text_fe_select(void);

#endif
