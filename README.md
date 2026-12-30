# Hilen GPU

The package provides devices, pipelines and surfaces for Hilen graphics.
The native build uses wgpu-native by default. On macOS ARM64, set
`GPU_BACKEND=dawn` when running `make package` to build with Dawn and Metal.
Both backends publish their selected archive under `target/package`.
On Apple silicon, `make package-ios-simulator GPU_BACKEND=dawn` builds the
Dawn archive for the iOS simulator in `target/ios-simulator`. Build the
matching `window` package first.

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
