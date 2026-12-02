# Hello, Window — the smallest Sharp GUI program

```sharp
mod app;

import (
    std.guikit.*
)

def main(args: string[]) {
    w := gui.window("Sharp GUI - hello", 640, 400);
    if(!w.is_open()) {
        println("the window would not open");
        return;
    }

    while(w.is_open()) {
        e := w.next_event();
        while(e.kind != EVENT_NONE) {
            if(e.kind == EVENT_QUIT) { w.close(); }
            e = w.next_event();
        }
        w.clear(gui.rgb(24, 28, 40));
        w.show();
    }
    println("window closed. bye.");
}
```

That is the whole program (`src/main.sharp`, without its comments). Notice what is
**not** here: no `native` block, no `load_library`, no `settings.json`, no mention
of SDL2. The GUI is a library that ships with Sharp — you just import `std.guikit`
and build from `gui.`. A program that never imports it carries none of it.

```
your program  ->  import std.guikit  ->  the sharpgui native backend  ->  SDL2  ->  a window
```

## SDL2

The GUI's native backend draws through SDL2:

- **Windows** — nothing to install: SDL2 is inside the `sharpgui.dll` that came with Sharp.
- **Raspberry Pi / Debian / Ubuntu** — `sudo apt install libsdl2-dev`

## Build and run

```sh
# from examples/gui/hello/src
sharpc main.sharp -o hello     # the installed `sharpc` already knows the gui library
sharp hello
```

A 640×400 window titled **"Sharp GUI - hello"** appears, filled a calm dark blue.
Click the X and the program prints `window closed. bye.` and ends.

The first `gui.window(...)` quietly loads the `sharpgui` native backend that was
installed beside the `sharp` runtime — you never load it yourself.

## Where to go from here

This is the bare window everything else is drawn on:

- **Drawing on the window** — boxes, lines, circles, pictures, text, and mouse/keyboard input: `examples/gui/shapes`.
- **Screens made of widgets** — `column { }`, `row { }`, `button(...)`, `text(...)`, state that redraws the screen: [the GUI guide](../../../doc/gui_guide.md).
- **A small 3D game** — a scene with models, light and a walking camera: `examples/gui/lantern_hunt`.

## The event codes

`window.next_event()` returns an `event`; its `kind` is one of the `EVENT_*`
constants. Those constants (`stdlib/std/guikit/platform/event.sharp`) and the `EVT_*`
enum in `stdlib/std/guikit/platform/native/sharpgui.cpp` are the **same numbers** and
must stay in step.
