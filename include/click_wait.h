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


#ifndef AI5_CLICK_WAIT_H
#define AI5_CLICK_WAIT_H

#include <stdbool.h>

/*
 * The engine's wait for a click (see click_wait.c for the whole picture).
 *
 * A wait: click_wait_begin, then click_wait_step at each step of its loop, then
 * click_wait_end. Waits nest (the empty menu runs a procedure that runs
 * System.wait).
 */
struct click_wait {
	bool up_was_down;
	bool a_was_down;
	bool gave_click; // a virtual click was given at the last step
};

enum click_wait_step {
	CLICK_WAIT_NONE,    // nothing: go on waiting
	CLICK_WAIT_HANDLED, // the engine did something (backlog, auto mode off)
	CLICK_WAIT_SKIP,    // Ctrl is held: skip the text
	CLICK_WAIT_CLICK,   // a click (or Enter, or space, or the engine's own click)
	CLICK_WAIT_AUTO,    // the auto mode turns the page
};

void click_wait_begin(struct click_wait *w);
void click_wait_end(struct click_wait *w);
enum click_wait_step click_wait_step(struct click_wait *w);
// for a wait that does not end by itself (the empty menu): the auto mode turns
// the page with a click, handled by the wait as any other click
void click_wait_give_click(struct click_wait *w);

#endif // AI5_CLICK_WAIT_H
