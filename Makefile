VERSION = v29.0.1.1
ZIP = wgpu-macos-aarch64-release.zip
SHA256 = a5797a37b1adf720bcd5dcffb291edbbd5b7b14be0a3874c28e6393a655a7a3e
WGPU = target/wgpu-$(VERSION)
WINDOW ?= target/window-0.3.0
REGISTRY = https://libs.hilen.dev/window/0.3.0
LIB = target/package/libhilen_gpu.a
FLAGS = -Inative -I$(WGPU)/include -I$(WINDOW)
SHADER = examples/triangle/triangle.wgsl

.PHONY: package check
package: $(LIB)

$(WGPU)/lib/libwgpu_native.a:
	mkdir -p $(WGPU)
	gh release download $(VERSION) -R gfx-rs/wgpu-native -p $(ZIP) -D $(WGPU) --clobber
	printf '%s  %s\n' $(SHA256) $(WGPU)/$(ZIP) | shasum -a 256 -c -
	unzip -oq $(WGPU)/$(ZIP) -d $(WGPU)

target/window-0.3.0/hilen_window.h:
	mkdir -p $(@D)
	curl -fsS $(REGISTRY)/$(@F) -o $@.part
	printf '%s  %s\n' d2f229937de89cd6dc8f22d074d556a778e971eaee60b774c0de21fb0a83f546 $@.part | shasum -a 256 -c -
	mv $@.part $@

target/window-0.3.0/libhilen_window.a:
	mkdir -p $(@D)
	curl -fsS $(REGISTRY)/$(@F) -o $@.part
	printf '%s  %s\n' e93676c51692d3ed1a3d98b394661d76d9ad292a8168ccf1d88873ea889952ca $@.part | shasum -a 256 -c -
	mv $@.part $@

$(LIB): native/gpu.c native/hilen_gpu.h native/render.h native/LICENSE.txt $(WINDOW)/hilen_window.h $(WGPU)/lib/libwgpu_native.a
	mkdir -p $(@D)
	$(CC) -std=c23 -O2 $(FLAGS) -c $< -o target/gpu.o
	/usr/bin/libtool -static -o $@ target/gpu.o $(WGPU)/lib/libwgpu_native.a
	cp native/hilen_gpu.h native/LICENSE.txt $(@D)/

target/test-metal: tests/metal.m $(LIB) $(WINDOW)/libhilen_window.a
	$(CC) -fobjc-arc $(FLAGS) $^ -o $@

target/test-pixels: tests/pixels.c $(LIB) $(WINDOW)/libhilen_window.a
	$(CC) -std=c23 $(FLAGS) $^ -o $@

check: target/test-metal target/test-pixels
	SDL_VIDEO_DRIVER=dummy target/test-metal < $(SHADER)
	target/test-pixels < $(SHADER)
