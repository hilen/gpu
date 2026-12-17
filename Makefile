VERSION = v29.0.1.1
ZIP = wgpu-macos-aarch64-release.zip
SHA256 = a5797a37b1adf720bcd5dcffb291edbbd5b7b14be0a3874c28e6393a655a7a3e
WGPU = target/wgpu-$(VERSION)
WINDOW ?= target/window
REGISTRY = https://libs.hilen.dev/window/0.1.0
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

target/window/hilen_window.h:
	mkdir -p $(@D)
	curl -fsS $(REGISTRY)/$(@F) -o $@.part
	printf '%s  %s\n' ca5eaf8e5814a44a856c3f223386f326eba8f9b770d4b30030ac62b95b79bc7d $@.part | shasum -a 256 -c -
	mv $@.part $@

target/window/libhilen_window.a:
	mkdir -p $(@D)
	curl -fsS $(REGISTRY)/$(@F) -o $@.part
	printf '%s  %s\n' 0abda1e9b994f83406aa1ee2ad917d17c6d4a26b28e4d99327e5c11bae9d4328 $@.part | shasum -a 256 -c -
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
