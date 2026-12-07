/* Copyright (C) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://gnu.org/licenses/>.
 */

/*
 * Auto mode (AUTOMODE=1). The A key switches it on and off; while it is on, a
 * wait for a click (System.wait, and the empty menu that waits for the click of
 * YU-NO's full screen pages) ends by itself when
 *   - AUTOMODEWAIT + characters of the page * AUTOMODEDELAY ms have passed, and
 *   - the voice of the page, if any, has ended AUTOMODEWAIT ms ago.
 * A click, Enter or space (SPACEADVANCE) switches it off without turning the
 * page. A mark (two triangles, in the game's own box if it has one) in the top
 * left corner of the screen shows it is on.
 */

#include <SDL.h>

#include "nulib.h"
#include "ai5.h"

#include "audio.h"
#include "automode.h"
#include "gfx_private.h"
#include "input.h"
#include "ui_frame.h"

#define LABEL_PAD 2
#define LABEL_ALPHA 153 // 60% black, without the game's box

static bool on = false;
static uint32_t wait_t0 = 0;
static unsigned chars = 0;
// the channel of the voice of this page, and when it was seen ending (0: not yet)
static bool voice = false;
static enum audio_channel voice_ch;
static uint32_t voice_end_t = 0;
static bool skip_next_wait = false;
static SDL_Texture *label = NULL;
static int label_w, label_h;

bool automode_is_on(void)
{
	return on;
}

static void automode_set(bool v)
{
	if (on == v)
		return;
	on = v;
	// the time of the page counts from its start, not from the key: a page
	// already read turns as soon as its time is over
	gfx_screen_dirty();
}

void automode_off(void)
{
	automode_set(false);
}

void automode_key_reset(bool *a_was_down)
{
	*a_was_down = config.automode && input_down(INPUT_A);
}

// A just pressed: on/off
void automode_key_check(bool *a_was_down)
{
	if (!config.automode)
		return;
	bool down = input_down(INPUT_A);
	if (down && !*a_was_down)
		automode_set(!on);
	*a_was_down = down;
}

void automode_char(void)
{
	chars++;
}

// a voice started on channel ch: the page waits for its end
void automode_voice(enum audio_channel ch)
{
	voice = true;
	voice_ch = ch;
	voice_end_t = 0;
}

// any other sound on ch: it no longer carries the voice
void automode_sound(enum audio_channel ch)
{
	if (voice && voice_ch == ch)
		voice = false;
}

void automode_wait_start(void)
{
	wait_t0 = SDL_GetTicks();
}

// the page is turned: what comes next belongs to the next page (the voice of a
// page starts before its text)
void automode_wait_end(void)
{
	chars = 0;
	voice = false;
}

bool automode_ready(void)
{
	if (!on)
		return false;
	uint32_t t = SDL_GetTicks();
	if (voice) {
		if (audio_is_playing(voice_ch)) {
			voice_end_t = 0;
			return false;
		}
		if (!voice_end_t)
			voice_end_t = t;
		if (t - voice_end_t < config.automode_wait)
			return false;
	}
	return t - wait_t0 >= config.automode_wait + chars * config.automode_delay;
}

void automode_skip_next_wait(bool skip)
{
	skip_next_wait = skip;
}

bool automode_take_skip(void)
{
	bool skip = skip_next_wait;
	skip_next_wait = false;
	return skip;
}

enum input_event_type automode_advance_key(void)
{
	if (input_down(INPUT_ACTIVATE))
		return INPUT_ACTIVATE;
	if (config.space_advance && input_down(INPUT_SPACE))
		return INPUT_SPACE;
	return INPUT_NONE;
}

/*
 * The mark: two equal triangles in a row (fast forward), white with a shadow.
 * One triangle, MARK_H rows: the width of each row, from the top; the second
 * triangle is the same, one pixel apart.
 */
#define MARK_H 12
static const int tri_w[MARK_H] = { 1, 3, 4, 6, 8, 9, 9, 8, 6, 4, 3, 1 };
#define TRI_W 9
#define MARK_W (TRI_W * 2 + 1)

static void fill_px(SDL_Surface *s, int x, int y, int w, SDL_Color c)
{
	SDL_Rect r = { x, y, w, 1 };
	SDL_CALL(SDL_FillRect, s, &r, SDL_MapRGBA(s->format, c.r, c.g, c.b, c.a));
}

static void draw_mark(SDL_Surface *s, int x, int y, SDL_Color c)
{
	for (int i = 0; i < 2; i++) {
		for (int row = 0; row < MARK_H; row++)
			fill_px(s, x + i * (TRI_W + 1), y + row, tri_w[row], c);
	}
}

static void make_label(void)
{
	// the mark and its shadow
	const int mark_w = MARK_W + 1, mark_h = MARK_H + 1;
	SDL_Surface *s = NULL;
	int x, y;
	if (ui_frame_available()) {
		// in the game's own box, with its pattern inside
		struct ui_frame_insets in = ui_frame_insets();
		label_w = in.l + LABEL_PAD + mark_w + LABEL_PAD + in.r;
		label_h = in.t + LABEL_PAD + mark_h + LABEL_PAD + in.b;
		s = ui_frame_make(label_w, label_h, true);
		x = in.l + LABEL_PAD;
		y = in.t + LABEL_PAD;
	}
	if (!s) {
		label_w = mark_w + LABEL_PAD * 2;
		label_h = mark_h + LABEL_PAD * 2;
		SDL_CTOR(SDL_CreateRGBSurfaceWithFormat, s, 0, label_w, label_h, 32,
				SDL_PIXELFORMAT_ARGB8888);
		SDL_CALL(SDL_FillRect, s, NULL, SDL_MapRGBA(s->format, 0, 0, 0, LABEL_ALPHA));
		x = y = LABEL_PAD;
	}
	draw_mark(s, x + 1, y + 1, (SDL_Color){ 0, 0, 0, 255 });
	draw_mark(s, x, y, (SDL_Color){ 255, 255, 255, 255 });

	SDL_CTOR(SDL_CreateTextureFromSurface, label, gfx.renderer, s);
	SDL_CALL(SDL_SetTextureBlendMode, label, SDL_BLENDMODE_BLEND);
	SDL_FreeSurface(s);
}

// called by gfx_update, after the game picture
void automode_draw(void)
{
	if (!on)
		return;
	if (!label)
		make_label();
	// always in the top left corner of the screen, whatever the picture
	SDL_Rect dst = { 0, 0, label_w, label_h };
	SDL_CALL(SDL_RenderCopy, gfx.renderer, label, NULL, &dst);
}
