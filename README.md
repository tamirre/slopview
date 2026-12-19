# slopview

A viewer for glTF and GLB models that shows everything in the file. Point it at a folder,
and it lists every model under it. Pick one to see it in 3D (lit, or its normals, its UVs,
its vertex colors, one bone's weights; with its skeleton, wireframe, normals, bounds), play
its animations, and read the file page by page: the node tree, every mesh's vertex
attributes, the materials, the images, the skins and clips, and the JSON itself.

Made for [headhunter](https://github.com/tamirre/headhunter)'s assets, built the way
[slop3d](https://github.com/tamirre/slop3d) is: C, raylib, memory in arenas, an immediate
mode UI.

```
./run.sh                                      # pick a folder or a model in the window
./run.sh ~/headhunter/assets                  # every model under it (or drop a folder on the window)
./run.sh path/to/model.glb                    # that one (the others next to it in the list)
./run.sh ~/headhunter/assets --check          # load every one, a line about each, then quit
./run.sh path/to/model.glb --shot             # a picture of each page (shot_0..7.png), then quit
```

Needs the system raylib (`pacman -S raylib`, or one installed in `/usr/local`). Under WSL,
`run.sh` sets `GALLIUM_DRIVER=d3d12` so it draws on the GPU, not in software.

`./build.sh windows` builds `bin/slopview.exe` from Linux, with mingw-w64
(`apt install gcc-mingw-w64-x86-64`). It downloads raylib's Windows build into `deps/` the first
time, and the exe needs no dlls. `./build.sh all` builds both.

The font and the shaders are compiled in, so `bin/slopview` can be copied elsewhere on its own
(to an x86-64 Linux with a glibc at least as new as the build machine's; if raylib was linked
as a shared library, it's needed there too).

| | |
|---|---|
| up / down | the next / previous model |
| 1 - 7 | the pages: Overview, Nodes, Meshes, Materials, Textures, Animation, JSON |
| drag / right-drag / wheel | turn / slide / zoom (on the view) |
| V | what the surface shows: lit, unlit, normals, uv checker, vertex colors, bone weights |
| X K N B G | wireframe, skeleton, normals, bounding box, grid |
| , . | the previous / next clip |
| [ ] | the previous / next bone (red in the skeleton; the one the weights view shows) |
| SPACE | pause the clip (the View panel's time slider scrubs it) |
| F | frame the model |
| O | open another folder or model |
| Tab, Enter, left / right | move through the View panel, press, change a value |
| PgUp PgDn Home End | scroll the page |

## How it works

**Two readers of the same file.** [cgltf](https://github.com/jkuhlmann/cgltf) parses it for
the pages: everything glTF has, down to each accessor's min and max and each sampler's wrap
mode. raylib's `LoadModel` loads it for drawing, and the Overview and Materials pages say
what raylib kept. raylib flattens the node tree into meshes, keeps one color and texture per
material slot, and samples clips 60 times a second.

cgltf is compiled here under names of its own (`src/gltf.h`). raylib has a copy inside it, but
that one is whatever version raylib was built with, and its structs may not match our header.

**Arenas** (`src/arena.h`, slop3d's), one per lifetime:

- the program's: the file list
- a file's (`LoadedFile.arena`): cgltf allocates through hooks that push into it, plus the
  image list and the name lists the UI shows. Opening the next file clears it in one step.
  (raylib's `Model` and textures are raylib's own allocations, handed back in `UnloadFile`.)
- a page's (`Page.arena`): the page's lines and nothing else, so they're one array that
  grows in place. Rebuilding a page clears its arena.
- a frame's: cleared at the top of every frame (the skin matrices)
- scratch (`GetScratch`): for the length of one function

The bottom of the view shows how much each arena holds.

**Immediate mode UI** (`src/ui.h`, from slop3d-demos' ui-demo). Each widget is one function
call that lays itself out, reads the input, records how to draw itself, and returns what
happened. The values it changes are the program's own. The View panel is a dozen lines:

```c
UICycle(&ui, "show", &v.mode, MODE_NAMES, MODE_COUNT);
UIToggle(&ui, "wireframe (X)", &v.wires);
if (file.clipCount > 0) UISlider(&ui, "time", &v.clipTime, 0, ClipLength(&file, v.clip), "%.2f s");
if (UIButton(&ui, "frame the model (F)")) FrameCamera(...);
```

Added for a tool: scroll regions that clip (`UIBeginScroll`), list rows (`UISelectable`),
pictures, and `UIWantsMouse`, so a drag on a panel doesn't turn the camera. A page with 20,000
lines of JSON costs only the lines on screen: the rest just move the layout cursor down.

**Skinning on the GPU** (`shaders/view.vs`, from slop3d-demos' skinning-demo): a matrix per
bone from the clip's pose, `inverse(bind) * pose`. Each vertex is the weighted mix of its four
bones' matrices.

## Where things are

```
src/main.c     the file list, loading (cgltf and raylib), the view and its switches, the UI
src/info.c     the pages: everything in a glTF file as lines of text
src/ui.c       the immediate mode UI
src/browser.c  the folder picker
src/arena.h    arenas (slop3d's)
src/gltf.c/h   cgltf, renamed
src/nogamepad.c  Windows: keeps raylib from looking for gamepads (slow to start)
src/embed.h    files compiled into the binary (the font, the shaders)
shaders/       the view's shader: skinning, and the view modes
```

## Credits

- [cgltf](https://github.com/jkuhlmann/cgltf) by Johannes Kuhlmann, MIT (its license at the end of `src/cgltf.h`)
- the font is m6x11plus by Daniel Linssen, as in slop3d
- `src/arena.h` and `src/ui.c` come from [slop3d-demos](https://github.com/tamirre/slop3d-demos)
