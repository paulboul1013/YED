#define main yed_main
#include "../main.c"
#undef main

static int failures;
static int checks;

static void expect_int(const char *name, const char *field, int actual, int expected) {
	checks++;
	if (actual != expected) {
		fprintf(stderr, "FAIL %s: %s expected %d, got %d\n", name, field, expected, actual);
		failures++;
	}
}

/* Make the next reads from stdin return exactly these bytes. */
static void feed_input(const char *bytes) {
	int fds[2];
	if (pipe(fds) == -1) {
		perror("pipe");
		exit(1);
	}
	if (write(fds[1], bytes, strlen(bytes)) != (ssize_t)strlen(bytes)) {
		perror("write");
		exit(1);
	}
	close(fds[1]);
	dup2(fds[0], STDIN_FILENO);
	close(fds[0]);
}

static void reset_editor(int rows, int cols) {
	for (int i = 0; i < E.numrows; i++) editor_free_row(&E.row[i]);
	free(E.row);
	memset(&E, 0, sizeof(E));
	E.screen_rows = 10;
	E.screen_cols = 80;
	char text[256];
	memset(text, 'a', cols);
	for (int i = 0; i < rows; i++) editor_insert_row(i, text, cols);
	E.dirty = 0;
}

static void press(const char *sequence) {
	feed_input(sequence);
	editor_process_keypress();
}

int main(void) {
	struct {
		const char *sequence;
		int key;
	} keys[] = {
		{"\x1b[1;5A", CTRL_ARROW_UP},
		{"\x1b[1;5B", CTRL_ARROW_DOWN},
		{"\x1b[1;5C", CTRL_ARROW_RIGHT},
		{"\x1b[1;5D", CTRL_ARROW_LEFT},
		{"\x1b[1;2C", ARROW_RIGHT}, /* Shift: plain arrow, not stray text */
		{"\x1b[1;3D", ARROW_LEFT},  /* Alt */
		{"\x1b[C", ARROW_RIGHT},
	};
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		feed_input(keys[i].sequence);
		expect_int(keys[i].sequence + 1, "key", editor_readkey(), keys[i].key);
	}

	reset_editor(30, 40);
	press("\x1b[1;5B");
	expect_int("ctrl-down", "cy", E.cy, YED_FAST_MOVE_STEP);
	press("\x1b[1;5C");
	expect_int("ctrl-right", "cx", E.cx, YED_FAST_MOVE_STEP);
	press("\x1b[1;5A");
	expect_int("ctrl-up", "cy", E.cy, 0);
	press("\x1b[1;5D");
	expect_int("ctrl-left", "cx", E.cx, 0);
	expect_int("modified arrows insert nothing", "dirty", E.dirty, 0);

	press("\x1b[1;5A");
	expect_int("ctrl-up stops at the first line", "cy", E.cy, 0);

	reset_editor(3, 40);
	press("\x1b[1;5B");
	expect_int("ctrl-down stops after the last line", "cy", E.cy, 3);

	reset_editor(2, 3);
	press("\x1b[1;5C");
	expect_int("ctrl-right wraps like arrow right", "cy", E.cy, 1);
	expect_int("ctrl-right wraps like arrow right", "cx", E.cx, 1);

	reset_editor(0, 0);
	printf("Ctrl arrows: %d/%d checks passed\n", checks - failures, checks);
	return failures ? 1 : 0;
}
