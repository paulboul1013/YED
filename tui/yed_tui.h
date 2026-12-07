/*
 * yed_tui: the C interface to the zenc-tui library (Zen C).
 *
 * tui/yed_tui.zc implements these functions on top of zenc-tui's TuiScreen,
 * TuiRenderer and widgets. `zc transpile` turns it into C, which is compiled
 * and linked with main.c like any other object file.
 *
 * Each frame: yed_tui_begin, draw with the functions below, then
 * yed_tui_render to get the bytes that bring the terminal up to date.
 * Only the cells that changed since the previous frame are written.
 */
#ifndef YED_TUI_H
#define YED_TUI_H

#include <stddef.h>

/* The styles the editor draws with. The colors live in yed_tui.zc; keep the
 * numbers in step with the YED_STYLE_* definitions there. */
enum yed_style {
	YED_STYLE_TEXT = 0,
	YED_STYLE_CURRENT_LINE,    /* background of the row the cursor is on */
	YED_STYLE_GUTTER,          /* line numbers */
	YED_STYLE_GUTTER_CURRENT,  /* the cursor row's line number */
	YED_STYLE_GUTTER_RULE,     /* the line between numbers and text */
	YED_STYLE_EMPTY,           /* "~" after the end of the file */
	YED_STYLE_COMMENT,
	YED_STYLE_KEYWORD1,
	YED_STYLE_KEYWORD2,
	YED_STYLE_STRING,
	YED_STYLE_NUMBER,
	YED_STYLE_MATCH,
	YED_STYLE_CONTROL,         /* a control character shown as ^X */
	YED_STYLE_STATUS_BADGE,
	YED_STYLE_STATUS,
	YED_STYLE_STATUS_MODIFIED,
	YED_STYLE_STATUS_MUTED,
	YED_STYLE_MESSAGE,
	YED_STYLE_WELCOME_TITLE,
	YED_STYLE_WELCOME_TEXT,
	YED_STYLE_COUNT
};

/* Starts a frame of `columns` x `rows` cells, all blank. */
void yed_tui_begin(int columns, int rows);

/* One character in one cell. `ch` is a Unicode code point. */
void yed_tui_put(int x, int y, int ch, int style);

/* `length` bytes of UTF-8 text from (x, y), clipped to the screen.
 * Returns the cells it took. */
int yed_tui_text(int x, int y, char *text, int length, int style);

/* Paints the background of `width` cells from (x, y) in `style`; text drawn
 * there afterwards keeps it. */
void yed_tui_fill(int x, int y, int width, int style);

/* The thumb of a scroll bar drawn over the column `x` from `y`, `height`
 * rows tall, for `total` rows of content of which `offset` is the first in
 * view. Nothing when everything fits. */
void yed_tui_scroll_thumb(int x, int y, int height, int total, int offset);

/* The status bar on row `y`: a badge, the file, a modified mark and,
 * on the right, `right`. */
void yed_tui_status_bar(int y, char *file, int modified, char *right);

/* The message bar on row `y`: `message` when it is not empty, otherwise
 * hints of the main keys. */
void yed_tui_message_bar(int y, char *message);

/* The welcome card in the middle of the text area. */
void yed_tui_welcome(int x, int y, int width, int height, char *version);

/* Ends the frame: the bytes to write, valid until the next call. */
char *yed_tui_render(size_t *length);

/* The next frame is written in full (after the terminal was cleared). */
void yed_tui_invalidate(void);

/* Row `y` of the last frame as UTF-8 text without trailing spaces, for
 * tests. Returns its length in bytes. */
int yed_tui_row_text(int y, char *buffer, int capacity);

#endif
