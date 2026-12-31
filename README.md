# Immediate-Renderer

An immediate-mode 2D rendering library for C++20. Unlike a retained-mode
renderer, nothing is kept between frames: every frame the application builds a
fresh `DrawList` of primitives (solid and textured quads, rounded rectangles,
lines, text) and the renderer uploads, batches and draws it.

The library ships an optional immediate-mode GUI layer (`IMMEDIATE_GUI`) that
mirrors, feature for feature, the retained-mode GUI of the companion
**Retained-Renderer / Impulse** project — same metrics, same colors, same
draw order — except that every widget re-emits its geometry each frame instead
of living in a retained scene graph.

## Backends

| Backend    | Status | Notes |
|------------|--------|-------|
| DirectX 9  | ✅     | `TEXCOORD0` as `SHORT2` with manual fold-back (no UNORM16 vertex type in D3D9) |
| DirectX 10 | ✅     | Exact-size staging textures for every upload |
| DirectX 11 | ✅     | Exact-size staging textures for every upload |
| DirectX 12 | ✅     | Manual descriptor heaps and command lists (no d3dx12) |
| OpenGL     | ✅     | WGL context + runtime `wglGetProcAddress`, GLSL 120 / 330-core |
| Vulkan     | ✅     | ASCII-embedded SPIR-V shaders, Y-flipped projection |
| GLFW       | ✅     | Window/input layer usable with any GL-capable backend (`--glfw`) |
| WebGL      | ✅     | Emscripten build, mirrors the OpenGL backend 1:1 (text stubbed: no FreeType on wasm) |
| Metal      | ⚠️     | Documented stub — requires macOS to implement and verify |

Verified on Windows with MSVC (`/utf-8 /W4 /permissive- /EHsc /std:c++20`,
static `/MT`): zero warnings, and a pixel-level smoke-test matrix
(6 backends × native/GLFW window layer).

## GUI layer

`ImmediateRenderer/GUI/` is a direct immediate-mode port of the Impulse GUI:
windows, tabs, subtabs, panels, charts, sliders, checkboxes, buttons, dropdowns,
list boxes, color pickers with HSV/opacity picking and `#RRGGBB NN%` codes,
tooltips, popups and keybind capture. Enable it with the `IMMEDIATE_GUI` CMake
option (mirrors `IMPULSE_GUI` in the reference project); nothing in the core
renderer depends on it.

## Building

- `build.cmd` — configure and build the default configuration.
- `buildtest.cmd <target>` — multi-backend test build into `build-test/`
  (DX9/10/11/12 + OpenGL + Vulkan + GLFW + GUI).
- `buildweb.cmd` — Emscripten WebGL build into `build-web/`.

Examples: `Demo` (renderer feature tour, `--smoke` writes a BMP for automated
pixel checks) and `GuiDemo` (full GUI window, `--smoke` capture mode).

## Credits

This entire codebase was completely coded by **qwen4-35b-a3b-nvfp4**.

Bundled third-party dependencies (see `Thirdparty/`): FreeType (font
rasterization), GLFW (window/input), Lucide (icon font).