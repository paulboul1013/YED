#define main yed_main
#define write capture_write
#include "../main.c"
#undef write
#undef main

static size_t written;
static int failures;
static int checks;

/* The bytes of the last refresh are counted, not shown. */
ssize_t capture_write(int fd, const void *buffer, size_t count) {
	(void)fd;
	(void)buffer;
	written = count;
	return count;
}

static void reset_editor(int rows) {
	for (int i = 0; i < E.numrows; i++) editor_free_row(&E.row[i]);
	free(E.row);
	memset(&E, 0, sizeof(E));
	E.screen_rows = 12;
	E.screen_cols = 60;
	for (int i = 0; i < rows; i++) editor_insert_row(E.numrows, "A", 1);
}

static void expect_row(const char *name, int row, const char *expected) {
	char line[1024];
	yed_tui_row_text(row, line, sizeof(line));
	checks++;
	if (strcmp(line, expected)) {
		fprintf(stderr, "FAIL %s: expected [%s], got [%s]\n", name, expected, line);
		failures++;
	}
}

static void expect_contains(const char *name, int row, const char *expected) {
	char line[1024];
	yed_tui_row_text(row, line, sizeof(line));
	checks++;
	if (!strstr(line, expected)) {
		fprintf(stderr, "FAIL %s: [%s] should contain [%s]\n", name, line, expected);
		failures++;
	}
}

static void expect_true(const char *name, int condition) {
	checks++;
	if (!condition) {
		fprintf(stderr, "FAIL %s\n", name);
		failures++;
	}
}

int main(void) {
	reset_editor(0);
	editor_refresh_screen();
	expect_row("welcome card top", 2, "  │ ~         ╭─ YED ────────────────────────────╮");
	expect_contains("welcome card title", 4, "Yet another EDitor");
	expect_contains("welcome card version", 5, "version " YED_VERSION);
	expect_contains("welcome card keys", 7, "^S  save");
	expect_row("status bar without a file", 12, " YED  [No Name]                   plain text  Ln 1/0  Col 1");
	expect_row("message bar shows the keys", 13, " ^S  save    ^F  find    ^Q  quit");

	reset_editor(3);
	E.filename = "notes.c";
	E.dirty = 1;
	editor_refresh_screen();
	expect_row("status bar marks a modified file", 12, " YED  notes.c *                   plain text  Ln 1/3  Col 1");
	E.dirty = 0;
	editor_refresh_screen();
	expect_row("saving removes the modified mark", 12, " YED  notes.c                     plain text  Ln 1/3  Col 1");
	editor_set_status_message("Saved");
	editor_refresh_screen();
	expect_row("message bar shows a message", 13, " Saved");
	editor_refresh_screen();
	expect_true("an unchanged frame writes no cells", written < 32);

	reset_editor(0);
	editor_insert_row(0, "\xe4\xb8\xad" "a", 4);
	editor_insert_row(1, "\x01" "b", 2);
	editor_refresh_screen();
	expect_row("a UTF-8 character keeps a column per byte", 0, "1 │ 中 a");
	expect_row("a control character is shown as a letter", 1, "2 │ Ab");

	reset_editor(40);
	E.cy = 39;
	editor_refresh_screen();
	expect_row("the scroll thumb leaves the track at the top", 0, "29 │ A");
	expect_row("the scroll thumb sits at the bottom of the track", 11, "40 ┃ A");

	reset_editor(0);
	printf("TUI screen: %d/%d checks passed\n", checks - failures, checks);
	return failures ? 1 : 0;
}
