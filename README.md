# MilkDropVK starter skeleton

This is a Linux-first starter skeleton for a future MilkDrop3-style rewrite using SDL2 and Vulkan.

## Requirements

- CMake 3.24+
- A C++20 compiler
- SDL2 development package
- Vulkan loader + headers
- A Vulkan-capable driver

On Debian/Ubuntu-like systems:

```bash
sudo apt install build-essential cmake libsdl2-dev libvulkan-dev pkg-config
```

On Fedora:

```bash
sudo dnf install gcc-c++ cmake SDL2-devel vulkan-loader-devel vulkan-headers pkgconf-pkg-config
```

## Build

```bash
cmake -S . -B build
cmake --build build -j
./build/milkdropvk
```

## Notes

- This starter intentionally favors a clean compile over feature completeness.
- The Vulkan renderer currently creates an instance/device/surface/swapchain, but does not yet record draw commands.
- The runtime, preset system, audio path, and legacy adapters are stubbed so you can incrementally port behavior.

## Framebuffer feedback milestone

See [FEEDBACK.md](FEEDBACK.md) for the two-image Vulkan feedback pipeline,
shader controls, synchronization design, and smoke-test checklist.
