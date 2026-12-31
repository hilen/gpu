WIN = target/win
WIN_CC = aarch64-w64-mingw32-clang
WIN_FLAGS = -std=gnu23 $(OPT) -I$(WIN)/include -I../window/native
WIN_RUNTIME = https://download.visualstudio.microsoft.com/download/pr/67cf767c-5e71-47c2-a54a-cd5631e28942
WIN_HASH = ba1aeca6d6470d2b3b318ec7bffb3e61f9a736cfb76d8a7d18e004a8e7c26651

$(WIN)/libcmt.lib:
	mkdir -p $(WIN)
	curl -fsSL --retry 2 -o $(WIN)/runtime.zip $(WIN_RUNTIME)/$(WIN_HASH)/Microsoft.VC.14.44.17.14.CRT.ARM64.Desktop.base.vsix
	echo "$(WIN_HASH)  $(WIN)/runtime.zip" | shasum -a 256 -c -
	unzip -jo $(WIN)/runtime.zip "*/arm64/libcmt.lib" -d $(WIN)

$(WIN)/lib/wgpu_native.lib:
	mkdir -p $(WIN)
	curl -fsSL --retry 2 -o $(WIN)/wgpu.zip https://github.com/gfx-rs/wgpu-native/releases/download/$(VERSION)/wgpu-windows-aarch64-msvc-release.zip
	echo "4a876421a8c1e5fe72f849b3722214280fe485cb1c56f77f8b0c82414be5b29f  $(WIN)/wgpu.zip" | shasum -a 256 -c -
	unzip -oq $(WIN)/wgpu.zip 'include/*' 'lib/wgpu_native.lib' -d $(WIN)

.PHONY: package-windows
package-windows: $(WIN)/libhilen_gpu.a

$(WIN)/libhilen_gpu.a: $(WIN)/lib/wgpu_native.lib $(WIN)/libcmt.lib native/gpu.c native/paint.c native/windows.c native/hilen_gpu.h native/render.h native/windows.mk
	$(WIN_CC) $(WIN_FLAGS) -c native/gpu.c -o $(WIN)/gpu.o
	$(WIN_CC) $(WIN_FLAGS) -c native/paint.c -o $(WIN)/paint.o
	$(WIN_CC) $(WIN_FLAGS) -c native/windows.c -o $(WIN)/services.o
	mkdir -p $(WIN)/objs
	cd $(WIN)/objs && llvm-ar x ../lib/wgpu_native.lib
	cd $(WIN) && for name in std_type_info_static delete_scalar delete_scalar_size; do \
	    llvm-ar p libcmt.lib "$$(llvm-ar t libcmt.lib | grep -F "\\arm64\\$$name.obj")" > objs/$$name.o || exit 1; done
	cd $(WIN) && for file in $$(llvm-nm -u -o objs/*.o | awk '/__imp_(GetProcAddress|LoadLibraryA|LoadLibraryExW|LoadLibraryExA|FreeLibrary)$$/ {split($$1,a,":");print a[1]}' | sort -u); do \
	    llvm-objcopy --redefine-sym __imp_GetProcAddress=hl_gpu_function --redefine-sym __imp_FreeLibrary=hl_gpu_release \
	        --redefine-sym __imp_LoadLibraryA=hl_gpu_module --redefine-sym __imp_LoadLibraryExA=hl_gpu_module_a \
	        --redefine-sym __imp_LoadLibraryExW=hl_gpu_module_w "$$file" || exit 1; done
	llvm-ar rcs $@ $(WIN)/objs/*.o $(WIN)/gpu.o $(WIN)/paint.o $(WIN)/services.o
