# YED — Yet another EDitor

## introduce
YED is a text editor built from scratch as a learning project

## build

The screen is drawn with [zenc-tui](https://github.com/pherrymason/zenc-tui),
a TUI library written in Zen C. `tui/yed_tui.zc` wraps it in plain C
functions (declared in `tui/yed_tui.h`); `zc transpile` turns it into C,
which is compiled and linked with `main.c`.

Needs the `zc` compiler and a checkout of zenc-tui (default `../zenc-tui`):

```sh
make                              # or: make ZENC_TUI=/path/to/zenc-tui
make test
./main file.c
```
