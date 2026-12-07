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
 * The screen of the native backlog (BACKLOG=1).
 *
 * It is drawn by the engine, over the game picture when it goes to the window
 * (like the "continues" mark of AUTOPAGEMARK): a darkened area in the game's own
 * box (game->ui_frame, if any), then the text of the entries. The game's surfaces are never touched, so nothing has to be put
 * back when it closes. The text is read from the entries (backlog.c), not drawn
 * by running them again: no script code runs while the backlog is open.
 *
 * Commands (in the wait for a click, and in the empty menu that waits for the
 * click of full screen pages):
 *   - up arrow or wheel up: open;
 *   - up/down arrows, wheel, page up/down: move between the entries;
 *     down past the last entry closes;
 *   - mouse: the entry under the cursor is selected;
 *   - Enter or left click on an entry: play its voice again;
 *   - Esc, right click, or left click outside the area: close.
 */

#include <stdlib.h>
#include <string.h>
#include <SDL.h>

#include "nulib.h"
#include "nulib/utfsjis.h"
#include "ai5.h"
#include "ai5/mes.h"

#include "audio.h"
#include "backlog.h"
#include "cursor.h"
#include "game.h"
#include "gfx_private.h"
#include "input.h"
#include "memory.h"
#include "ui_frame.h"
#include "vm.h"

#define FONT_SIZE 16
#define LINE_H 18
#define ENTRY_GAP 8
#define PAD 12        // margin of the text, without the game's box
#define FRAME_PAD 10  // margin of the text inside the game's box
#define ICON_W 20     // column on the left of the text, for the voice mark
#define DIM_ALPHA 192 // about 75% black
#define REPEAT_DELAY 400
#define REPEAT_RATE 70

static const SDL_Color color_text = { 225, 225, 225, 255 };
static const SDL_Color color_shadow = { 0, 0, 0, 255 };
// speaker and arrows: white with a shadow, as the text
static const SDL_Color color_icon = { 255, 255, 255, 255 };

// in the text of an entry, a color change: (COLOR_TOKEN | 0xRRGGBB)
#define COLOR_TOKEN 0x80000000u
#define IS_COLOR(ch) ((ch) & COLOR_TOKEN)

struct view_line {
	uint32_t *chars;
	unsigned nr;
};

struct view_entry {
	struct view_line *lines;
	unsigned nr_lines;
	int y; // top, in the content (0 = top of the first entry)
	int h;
	const char *voice;
};

static struct {
	bool open;
	SDL_Rect r;
	struct view_entry *entries;
	unsigned nr;
	int sel;
	int scroll;
	int content_h;
	int pad_x, pad_y;
	SDL_Texture *texture;
	SDL_Texture *frame; // the game's box around the area, or NULL
	bool voice_played;
	int weight;
} view;

// the text of an entry as code points, '\n' for a line break of the script
static uint32_t *entry_text(const uint8_t *d, unsigned len, unsigned *n_out)
{
	const uint8_t zen = mes_code_tables.stmt_op_to_int[MES_STMT_ZENKAKU];
	const uint8_t han = mes_code_tables.stmt_op_to_int[MES_STMT_HANKAKU];
	uint32_t *out = xcalloc(len + 1, sizeof(uint32_t));
	unsigned n = 0;
	unsigned i = 0;
	while (i < len) {
		uint8_t b = d[i];
		if (b == BACKLOG_ESC) {
			if (i + 4 < len && d[i+1] == BACKLOG_COLOR) {
				out[n++] = COLOR_TOKEN | (d[i+2] << 16) | (d[i+3] << 8) | d[i+4];
				i += 5;
				continue;
			}
			if (i + 1 < len && d[i+1] == BACKLOG_NEWLINE)
				out[n++] = '\n';
			i += 2;
			continue;
		}
		if (b == zen || b == han) {
			i++;
		} else if (b < 0x20) {
			// end of a statement (0), or a byte that is not text (for libai5 any
			// byte that is not a zenkaku lead byte is "hankaku", 0 included)
			i++;
			continue;
		}
		// text up to its terminator (with a prefix, or unprefixed as the name of
		// the protagonist in YU-NO); a zenkaku lead byte at the end is dropped
		while (i < len && d[i]) {
			if (mes_char_is_zenkaku(d[i]) && i + 1 >= len) {
				i = len;
				break;
			}
			int ch;
			const char *next = sjis_char2unicode((const char*)d + i, &ch);
			unsigned step = (const uint8_t*)next - (d + i);
			i += step ? step : 1;
			out[n++] = ch;
		}
	}
	// no empty lines at the end
	while (n > 0 && out[n-1] == '\n')
		n--;
	*n_out = n;
	return out;
}

static int char_w(uint32_t ch)
{
	return IS_COLOR(ch) ? 0 : gfx_text_engine_advance(ch);
}

static bool is_space(uint32_t ch)
{
	return ch == ' ' || ch == 0x3000;
}

static void add_line(struct view_entry *e, const uint32_t *chars, unsigned nr)
{
	e->lines = xrealloc(e->lines, (e->nr_lines + 1) * sizeof(struct view_line));
	struct view_line *l = &e->lines[e->nr_lines++];
	l->chars = xcalloc(nr + 1, sizeof(uint32_t));
	memcpy(l->chars, chars, nr * sizeof(uint32_t));
	l->nr = nr;
}

// split the text in lines that fit in max_w: at the last space if there is one
static void wrap_entry(struct view_entry *e, const uint32_t *text, unsigned n, int max_w)
{
	unsigned start = 0;
	while (start < n) {
		int x = 0;
		int brk = -1;
		unsigned i = start;
		while (i < n && text[i] != '\n') {
			int w = char_w(text[i]);
			if (x + w > max_w && i > start)
				break;
			if (is_space(text[i]))
				brk = i;
			x += w;
			i++;
		}
		unsigned end = i, next = i;
		if (i < n && text[i] == '\n') {
			next = i + 1;
		} else if (i < n) {
			// line full: break at the last space, if any
			if (brk > (int)start) {
				end = brk;
				next = brk + 1;
			}
			// a line broken automatically does not start with a space
			while (next < n && is_space(text[next]))
				next++;
		}
		add_line(e, text + start, end - start);
		start = next;
		// a line break at the end of the text: one empty line, then stop
		if (start == n && i < n && text[i] == '\n')
			add_line(e, text + start, 0);
	}
	if (!e->nr_lines)
		add_line(e, text, 0);
}

static int view_h(void)
{
	return view.r.h - view.pad_y * 2;
}

static void build_entries(void)
{
	view.nr = backlog_native_count();
	view.entries = xcalloc(view.nr, sizeof(struct view_entry));
	const int max_w = view.r.w - view.pad_x * 2 - ICON_W;
	int y = 0;
	for (unsigned i = 0; i < view.nr; i++) {
		struct view_entry *e = &view.entries[i];
		unsigned len, n;
		const uint8_t *d = backlog_native_entry(i, &len);
		uint32_t *text = entry_text(d, len, &n);
		wrap_entry(e, text, n, max_w);
		free(text);
		e->voice = backlog_native_entry_voice(i);
		e->y = y;
		e->h = e->nr_lines * LINE_H;
		y += e->h + ENTRY_GAP;
	}
	view.content_h = y > 0 ? y - ENTRY_GAP : 0;
}

static void free_entries(void)
{
	for (unsigned i = 0; i < view.nr; i++) {
		for (unsigned j = 0; j < view.entries[i].nr_lines; j++)
			free(view.entries[i].lines[j].chars);
		free(view.entries[i].lines);
	}
	free(view.entries);
	view.entries = NULL;
	view.nr = 0;
}

// scroll so that the selected entry is in view
static void scroll_to_selected(void)
{
	struct view_entry *e = &view.entries[view.sel];
	if (e->y + e->h > view.scroll + view_h())
		view.scroll = e->y + e->h - view_h();
	if (e->y < view.scroll)
		view.scroll = e->y;
	view.scroll = max(0, min(view.scroll, max(0, view.content_h - view_h())));
}

static void fill(SDL_Surface *s, int x, int y, int w, int h, SDL_Color c)
{
	SDL_Rect r = { x, y, w, h };
	SDL_CALL(SDL_FillRect, s, &r, SDL_MapRGBA(s->format, c.r, c.g, c.b, c.a));
}

// a triangle 9 wide and 5 high, pointing up (dir < 0) or down: more text there
static void draw_arrow(SDL_Surface *s, int x, int y, int dir, SDL_Color c)
{
	static const int len[] = { 9, 7, 5, 3, 1 };
	for (int pass = 0; pass < 2; pass++) {
		SDL_Color col = pass ? c : color_shadow;
		int o = pass ? 0 : 1;
		for (int i = 0; i < 5; i++) {
			int row = dir > 0 ? i : 4 - i;
			fill(s, x + o + (9 - len[i]) / 2, y + o + row, len[i], 1, col);
		}
	}
}

// draw a small picture: '#' = color, '.' = nothing; with its shadow
static void draw_bitmap(SDL_Surface *s, int x, int y, const char **rows, int h, SDL_Color c)
{
	for (int pass = 0; pass < 2; pass++) {
		for (int r = 0; r < h; r++) {
			for (int k = 0; rows[r][k]; k++) {
				if (rows[r][k] != '#')
					continue;
				if (pass == 0)
					fill(s, x + k + 1, y + r + 1, 1, 1, color_shadow);
				else
					fill(s, x + k, y + r, 1, 1, c);
			}
		}
	}
}

// the entry has a voice: a speaker with two sound waves, 13x11, centered on the
// line of text (y = its top; the glyphs fill y .. y + 15)
static void draw_voice_mark(SDL_Surface *s, int x, int y, SDL_Color c)
{
	static const char *sound[] = {
		".....#.......",
		"....##....#..",
		"...###.....#.",
		"######..#...#",
		"######...#..#",
		"######...#..#",
		"######...#..#",
		"######..#...#",
		"...###.....#.",
		"....##....#..",
		".....#.......",
	};
	draw_bitmap(s, x, y + (16 - 11) / 2, sound, 11, c);
}

// a color of the game's text, as the player saw it
static SDL_Color token_color(uint32_t tok)
{
	return (SDL_Color) { (tok >> 16) & 0xff, (tok >> 8) & 0xff, tok & 0xff, 255 };
}

static void render(void)
{
	SDL_Surface *s;
	SDL_CTOR(SDL_CreateRGBSurfaceWithFormat, s, 0, view.r.w, view.r.h, 32,
			SDL_PIXELFORMAT_ARGB8888);
	SDL_CALL(SDL_FillRect, s, NULL, SDL_MapRGBA(s->format, 0, 0, 0, 0));

	gfx_text_engine_begin(FONT_SIZE, view.weight);
	const int top = view.pad_y;
	for (unsigned i = 0; i < view.nr; i++) {
		struct view_entry *e = &view.entries[i];
		if (e->y + e->h <= view.scroll || e->y >= view.scroll + view_h())
			continue;
		// the selected entry: a lighter band behind it
		if ((int)i == view.sel) {
			int y0 = max(0, top + e->y - view.scroll - 3);
			int y1 = min(view.r.h, top + e->y - view.scroll + e->h + 2);
			fill(s, view.pad_x - 6, y0, view.r.w - (view.pad_x - 6) * 2, y1 - y0, (SDL_Color){ 255, 255, 255, 48 });
		}
		SDL_Color c = color_text;
		for (unsigned j = 0; j < e->nr_lines; j++) {
			int ly = e->y + j * LINE_H - view.scroll;
			struct view_line *l = &e->lines[j];
			// only whole lines (the colors of the others still count)
			bool visible = ly >= 0 && ly + LINE_H <= view_h();
			if (visible && j == 0 && e->voice)
				draw_voice_mark(s, view.pad_x, top + ly, color_icon);
			int x = view.pad_x + ICON_W;
			for (unsigned k = 0; k < l->nr; k++) {
				if (IS_COLOR(l->chars[k])) {
					c = token_color(l->chars[k]);
					continue;
				}
				if (!visible)
					continue;
				gfx_text_engine_draw(s, x + 1, top + ly + 1, l->chars[k], color_shadow);
				gfx_text_engine_draw(s, x, top + ly, l->chars[k], c);
				x += gfx_text_engine_advance(l->chars[k]);
			}
		}
	}
	gfx_text_engine_end();

	// more text above or below
	if (view.scroll > 0)
		draw_arrow(s, view.r.w / 2 - 4, view.pad_y - 9, -1, color_icon);
	if (view.scroll + view_h() < view.content_h)
		draw_arrow(s, view.r.w / 2 - 4, view.r.h - view.pad_y + 4, 1, color_icon);

	if (view.texture)
		SDL_DestroyTexture(view.texture);
	SDL_CTOR(SDL_CreateTextureFromSurface, view.texture, gfx.renderer, s);
	SDL_CALL(SDL_SetTextureBlendMode, view.texture, SDL_BLENDMODE_BLEND);
	SDL_FreeSurface(s);
	gfx_screen_dirty();
}

bool backlog_view_is_open(void)
{
	return view.open;
}

// called by gfx_update, after the game picture
void backlog_view_draw(void)
{
	if (!view.open || !view.texture)
		return;
	SDL_CALL(SDL_SetRenderDrawBlendMode, gfx.renderer, SDL_BLENDMODE_BLEND);
	SDL_CALL(SDL_SetRenderDrawColor, gfx.renderer, 0, 0, 0, DIM_ALPHA);
	SDL_CALL(SDL_RenderFillRect, gfx.renderer, &view.r);
	SDL_CALL(SDL_SetRenderDrawColor, gfx.renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
	SDL_CALL(SDL_SetRenderDrawBlendMode, gfx.renderer, SDL_BLENDMODE_NONE);
	if (view.frame)
		SDL_CALL(SDL_RenderCopy, gfx.renderer, view.frame, NULL, &view.r);
	SDL_CALL(SDL_RenderCopy, gfx.renderer, view.texture, NULL, &view.r);
}

// the entry under the point (x,y) of the screen, or -1
static int entry_at(int x, int y)
{
	if (x < view.r.x || x >= view.r.x + view.r.w || y < view.r.y + view.pad_y
			|| y >= view.r.y + view.pad_y + view_h())
		return -1;
	int cy = y - view.r.y - view.pad_y + view.scroll;
	for (unsigned i = 0; i < view.nr; i++) {
		struct view_entry *e = &view.entries[i];
		if (cy >= e->y - ENTRY_GAP / 2 && cy < e->y + e->h + ENTRY_GAP / 2)
			return i;
	}
	return -1;
}

static bool point_in_view(int x, int y)
{
	return x >= view.r.x && x < view.r.x + view.r.w && y >= view.r.y && y < view.r.y + view.r.h;
}

// a key that moves the selection: once when pressed, then repeated while held
struct repeat_key {
	enum input_event_type type;
	bool down;
	uint32_t next_t;
};

static bool repeat_key_fire(struct repeat_key *k)
{
	bool down = input_down(k->type);
	uint32_t t = SDL_GetTicks();
	bool fire = false;
	if (down && !k->down) {
		fire = true;
		k->next_t = t + REPEAT_DELAY;
	} else if (down && t >= k->next_t) {
		fire = true;
		k->next_t = t + REPEAT_RATE;
	}
	k->down = down;
	return fire;
}

static void play_voice(int i)
{
	if (i < 0 || !view.entries[i].voice)
		return;
	audio_se_play(view.entries[i].voice, 0);
	view.voice_played = true;
}

static void wait_until_up(void)
{
	_input_wait_until_up(INPUT_ACTIVATE);
	_input_wait_until_up(INPUT_CANCEL);
	_input_wait_until_up(INPUT_DOWN);
	input_wheel_take();
}

static void view_run(void)
{
	if (!backlog_native_count() || gfx.hidden)
		return;

	if (game->picture_rect)
		game->picture_rect(&view.r);
	else
		view.r = (SDL_Rect) { 0, 0, gfx_view.w, gfx_view.h };

	// the game's box around the area, if it has one
	view.pad_x = view.pad_y = PAD;
	SDL_Surface *frame = ui_frame_make(view.r.w, view.r.h, false);
	if (frame) {
		struct ui_frame_insets in = ui_frame_insets();
		view.pad_x = max(in.l, in.r) + FRAME_PAD;
		view.pad_y = max(in.t, in.b) + FRAME_PAD;
		SDL_CTOR(SDL_CreateTextureFromSurface, view.frame, gfx.renderer, frame);
		SDL_CALL(SDL_SetTextureBlendMode, view.frame, SDL_BLENDMODE_BLEND);
		SDL_FreeSurface(frame);
	}

	// the weight of the game's text now
	view.weight = mem_get_sysvar16(mes_sysvar16_font_weight);
	gfx_text_engine_begin(FONT_SIZE, view.weight);
	build_entries();
	gfx_text_engine_end();
	view.sel = view.nr - 1;
	// the most recent entry at the bottom
	view.scroll = max(0, view.content_h - view_h());
	view.voice_played = false;
	scroll_to_selected();
	view.open = true;
	render();

	// a key held when the backlog opens (the up arrow that opened it) repeats
	// only after the delay
	uint32_t t = SDL_GetTicks();
	struct repeat_key keys[] = {
		{ INPUT_UP, input_down(INPUT_UP), t + REPEAT_DELAY },
		{ INPUT_DOWN, input_down(INPUT_DOWN), t + REPEAT_DELAY },
		{ INPUT_PAGE_UP, input_down(INPUT_PAGE_UP), t + REPEAT_DELAY },
		{ INPUT_PAGE_DOWN, input_down(INPUT_PAGE_DOWN), t + REPEAT_DELAY },
	};
	const int page = max(1, view_h() / (LINE_H * 2 + ENTRY_GAP));
	unsigned mouse_x, mouse_y;
	cursor_get_pos(&mouse_x, &mouse_y);

	while (true) {
		vm_peek();

		int move = -input_wheel_take();
		if (repeat_key_fire(&keys[0])) move--;
		if (repeat_key_fire(&keys[1])) move++;
		if (repeat_key_fire(&keys[2])) move -= page;
		if (repeat_key_fire(&keys[3])) move += page;

		if (input_down(INPUT_CANCEL))
			break;

		unsigned mx, my;
		cursor_get_pos(&mx, &my);
		if (input_down(INPUT_ACTIVATE)) {
			bool mouse = SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK;
			if (mouse && !point_in_view(mx, my))
				break;
			play_voice(mouse ? entry_at(mx, my) : view.sel);
			_input_wait_until_up(INPUT_ACTIVATE);
		}

		int sel = view.sel;
		if (mx != mouse_x || my != mouse_y) {
			int i = entry_at(mx, my);
			if (i >= 0)
				sel = i;
			mouse_x = mx;
			mouse_y = my;
		}
		if (move) {
			// down past the last entry closes
			if (sel + move >= (int)view.nr)
				break;
			sel = max(0, sel + move);
		}
		if (sel != view.sel) {
			view.sel = sel;
			scroll_to_selected();
			render();
		}
		vm_delay(16);
	}

	if (view.voice_played && audio_is_playing(AUDIO_CH_SE(0)))
		audio_se_stop(0);
	view.open = false;
	if (view.texture) {
		SDL_DestroyTexture(view.texture);
		view.texture = NULL;
	}
	if (view.frame) {
		SDL_DestroyTexture(view.frame);
		view.frame = NULL;
	}
	free_entries();
	gfx_screen_dirty();
	gfx_update();
	// the click or key that closed the backlog does not go to the game
	wait_until_up();
}

/*
 * In a wait for a click: start with backlog_view_reset, then call
 * backlog_view_check at each step. With up_key, the up arrow opens it too
 * (not in a menu with entries, where it moves the cursor). Returns true if the
 * backlog was opened (and is now closed).
 */
void backlog_view_reset(bool *up_was_down)
{
	if (!backlog_native_enabled())
		return;
	input_wheel_take();
	*up_was_down = input_down(INPUT_UP);
}

bool backlog_view_check(bool up_key, bool *up_was_down)
{
	if (!backlog_native_enabled())
		return false;
	bool open = input_wheel_take() > 0;
	if (up_key) {
		bool down = input_down(INPUT_UP);
		if (down && !*up_was_down)
			open = true;
		*up_was_down = down;
	}
	if (!open || !backlog_native_count())
		return false;
	view_run();
	*up_was_down = input_down(INPUT_UP);
	return true;
}
