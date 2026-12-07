#define main yed_main
#include "../main.c"
#undef main

static int failures;
static int checks;

static void feed_input(const char *bytes, size_t length) {
	int fds[2];
	if (pipe(fds) == -1 || write(fds[1], bytes, length) != (ssize_t)length) {
		perror("pipe");
		exit(1);
	}
	close(fds[1]);
	dup2(fds[0], STDIN_FILENO);
	close(fds[0]);
}

static void reset_editor(const char **lines, int count) {
	for (int i = 0; i < E.numrows; i++) editor_free_row(&E.row[i]);
	free(E.row);
	memset(&E, 0, sizeof(E));
	E.screen_rows = 10;
	E.screen_cols = 80;
	for (int i = 0; i < count; i++) editor_insert_row(i, (char *)lines[i], strlen(lines[i]));
}

/* Put the cursor at (cy, cx), press the key bytes, and check the result. */
static void check(const char *name, const char *line, int cx, const char *key, size_t key_length,
		const char *expected, int expected_cx) {
	const char *lines[] = {line};
	reset_editor(lines, 1);
	E.cx = cx;
	feed_input(key, key_length);
	editor_process_keypress();
	checks++;
	if (E.row[0].size != (int)strlen(expected) || memcmp(E.row[0].chars, expected, E.row[0].size) ||
			E.cx != expected_cx) {
		fprintf(stderr, "FAIL %s: expected [%s] cx %d, got [%.*s] cx %d\n", name, expected,
				expected_cx, E.row[0].size, E.row[0].chars, E.cx);
		failures++;
	}
}

#define CTRL_BACKSPACE "\x08", 1
#define BACKSPACE_KEY "\x7f", 1

int main(void) {
	check("deletes the word before the cursor", "int count", 9, CTRL_BACKSPACE, "int ", 4);
	check("deletes spaces then the word", "int count   ", 12, CTRL_BACKSPACE, "int ", 4);
	check("deletes only up to the cursor", "hello world", 3, CTRL_BACKSPACE, "lo world", 0);
	check("underscore and digits are part of a word", "a my_var2", 9, CTRL_BACKSPACE, "a ", 2);
	check("punctuation run is deleted alone", "foo(bar));", 10, CTRL_BACKSPACE, "foo(bar", 7);
	check("word stops at punctuation", "foo.bar", 7, CTRL_BACKSPACE, "foo.", 4);
	check("vs code sends ctrl + backspace as ^W", "int count", 9, "\x17", 1, "int ", 4);
	check("plain backspace still deletes one char", "int count", 9, BACKSPACE_KEY, "int coun", 8);

	const char *lines[] = {"first", "second"};
	reset_editor(lines, 2);
	E.cy = 1;
	feed_input(CTRL_BACKSPACE);
	editor_process_keypress();
	checks++;
	if (E.numrows != 1 || E.row[0].size != 11 || memcmp(E.row[0].chars, "firstsecond", 11) || E.cx != 5) {
		fprintf(stderr, "FAIL line start joins with the previous line\n");
		failures++;
	}

	reset_editor(lines, 0);
	printf("Ctrl backspace: %d/%d checks passed\n", checks - failures, checks);
	return failures ? 1 : 0;
}
