# recomp-vulkan-core

Native Vulkan device and window support for C++20 renderers. This library loads
the system Vulkan driver at runtime. The application owns the command stream,
shader translation, frame timing and content.

## Using the library

Add this repository as a pinned submodule. Include it with `add_subdirectory`
and link `recomp-vulkan::core`. Supply Vulkan headers through the installed
SDK or `VKHOST_VULKAN_HEADERS`. The SDL2 window adapter is a separate
`vkhost_window` target.

- `vkhost::Device` selects a Vulkan 1.3 adapter using named features, queue
  and surface support. `Recorder` uses dynamic rendering and synchronization2.
  Keep the device alive until the last recorder and presenter have been destroyed.
- `vkhost::Presenter` accepts finished images, retains the latest for redraw
  and supports PNG capture. Supply `retro-runtime::presentation` from
  [recomp-presentation-core](https://github.com/RetroPortingToolKit/recomp-presentation-core)
  before adding this library, or set `VKHOST_PRESENTATION_SOURCE` to its source directory.
- `vkhost::Dispatch` opens a Vulkan 1.2 instance for renderers that choose an
  adapter after inspecting the first draw. Pass the required feature chain to
  `start` after selecting a device and queue family. The renderer owns its
  pipeline cache, render passes and command buffers. `Display` takes ownership
  of the surface and exposes FIFO presentation with timed acquisition. Stop
  workers and destroy all dependent objects before the dispatch object.
  Set `VKHOST_PRESENTER=OFF` for this path alone. It needs neither SDL2 nor
  the presentation library.

## Standalone checks

Install the Vulkan SDK with validation layers, a graphics driver and SDL2.
Use a desktop session for hidden presentation checks.

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DVKHOST_PRESENTATION_SOURCE=../recomp-presentation-core
cmake --build build
ctest --test-dir build --output-on-failure
```

Tests cover device selection, dispatch, memory, command recording, image
transfers, PNG output and presentation on the available adapters.

## Provenance

Extracted from the native PS3 renderer's device layer. Loader and swapchain
design also derives from x360llr. MIT license. The Vulkan SDK, SDL2 and
presentation library are separate dependencies.
