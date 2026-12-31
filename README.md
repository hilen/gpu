# Hilen graphics

The [gpu package](export.hl) provides devices, pipelines and surfaces.
Keep [window](https://github.com/hilen/window) beside this checkout and
build the matching window runtime first.

On Apple silicon, `make package` uses Dawn and Metal. Use
`make package-ios-simulator` for the iOS simulator. For Android, set
`ANDROID_NDK_HOME` and run `make package-android` on macOS. This build
links Dawn to Android's Vulkan and native window services.

For Windows Arm64, put the LLVM MinGW tools on the search path and run
`make package-windows` on macOS. The runtime links wgpu-native to Direct3D 12.
Linux uses wgpu-native and a static SwiftShader software renderer. Set
`SWIFT_SRC` to the SwiftShader source folder or use the Nix input in
[linux.mk](native/linux.mk).

The [pixel test](tests/portable/main.hl) compares offscreen pixels before
and after upload. The [presentation test](tests/presentation/main.hl)
draws three frames and uploads an image. Surfaces that accept only red-first
pixels use a conversion pass. The public upload format stays blue-first.

Use `request_surface` on the window thread to get a ready device and
surface. Keep the returned owner alive while drawing. For offscreen
rendering, request a device and then create an offscreen surface.
Set `HILEN_GPU_DIAGNOSTICS=1` to print the backend, revision and adapter.

The shared native painter submits ordered draw batches. It accepts
color textures and glyph masks, and applies rectangular and stencil
clips while rendering to a window or an offscreen surface.
Use `hl_gpu_paint_new_samples` with 4 samples to smooth edges. The default
painter uses 1 sample.

Run `make check` with the selected backend to test shader rendering, pixel
upload and readback, device loss, and Metal layer resizing on macOS.

The [painter package](painter/export.hl) records drawing commands for
a device and presents them on a surface. Build the `window`, `gpu`,
`images` and `draw` archives before running `hl build -O0 --lib painter`.
