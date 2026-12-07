CFLAGS = -Wall -Wextra -pedantic -std=c99

# zenc-tui (Zen C) draws the screen. tui/yed_tui.zc is transpiled to C with
# zc and linked like any other object file; main.c sees only tui/yed_tui.h.
ZC ?= zc
ZENC_TUI ?= ../zenc-tui
TUI_SOURCES = tui/yed_tui.zc $(wildcard $(ZENC_TUI)/src/*.zc $(ZENC_TUI)/src/widgets/*.zc)
# The generated C is GNU C, and the library's own warnings are not ours.
TUI_CFLAGS = -std=gnu11 -O2 -w
TUI_OBJECT = build/yed_tui.o
LDLIBS = -lm

main: main.c tui/yed_tui.h $(TUI_OBJECT)
	$(CC) main.c $(TUI_OBJECT) -o main $(CFLAGS) $(LDLIBS)

build/yed_tui.c: $(TUI_SOURCES)
	@mkdir -p build
	$(ZC) transpile -q -I $(ZENC_TUI)/src tui/yed_tui.zc -o $@

$(TUI_OBJECT): build/yed_tui.c
	$(CC) -c $< -o $@ $(TUI_CFLAGS)

clean:
	rm -f main
	rm -rf build

test: $(TUI_OBJECT)
	@test_binary=$$(mktemp /tmp/yed-test.XXXXXX) || exit 1; \
	trap 'rm -f "$$test_binary"' EXIT; \
	for test_source in tests/line_numbers.c tests/horizontal_scroll.c tests/tui_screen.c tests/ctrl_arrow.c tests/ctrl_backspace.c; do \
		$(CC) "$$test_source" $(TUI_OBJECT) -o "$$test_binary" $(CFLAGS) $(LDLIBS) && "$$test_binary" || exit 1; \
	done

.PHONY: clean test
