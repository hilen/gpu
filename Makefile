VERSION = v29.0.1.1
SYSTEM = $(shell uname -s)
ARCH = $(shell uname -m)
ifeq ($(SYSTEM),Linux)
ifneq ($(filter aarch64 arm64,$(ARCH)),)
ZIP = wgpu-linux-aarch64-release.zip
SHA256 = 015fcdf1dbae82e614a783cc38017e5399ae0927a889fe9b69c9b664bc61b47a
else ifeq ($(ARCH),x86_64)
ZIP = wgpu-linux-x86_64-release.zip
SHA256 = 95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a
else
$(error Unsupported Linux architecture $(ARCH))
endif
WINDOW ?= ../window/target/package
HEADERS = $(WINDOW)/hilen_window_linux.h
LDLIBS += -ldl -pthread -lm
else ifeq ($(SYSTEM),Darwin)
ZIP = wgpu-macos-aarch64-release.zip
SHA256 = a5797a37b1adf720bcd5dcffb291edbbd5b7b14be0a3874c28e6393a655a7a3e
else
$(error Unsupported system $(SYSTEM). On Windows use windows.ps1)
endif
WGPU = target/wgpu-$(VERSION)/$(basename $(ZIP))
ARCHIVE = $(or $(WGPU_ZIP),$(WGPU)/$(ZIP))
WINDOW ?= target/window-0.3.0
REGISTRY = https://libs.hilen.dev/window/0.3.0
LIB = target/package/libhilen_gpu.a
FLAGS = -Inative -I$(WGPU)/include -I$(WINDOW)
SHADER = examples/triangle/triangle.wgsl

.PHONY: package check
package: $(LIB)

$(WGPU)/lib/libwgpu_native.a: $(WGPU_ZIP)
	mkdir -p $(WGPU)
ifndef WGPU_ZIP
	curl -fsSL -o $(WGPU)/$(ZIP) https://github.com/gfx-rs/wgpu-native/releases/download/$(VERSION)/$(ZIP)
endif
	printf '%s  %s\n' $(SHA256) "$(ARCHIVE)" | shasum -a 256 -c -
	unzip -oq "$(ARCHIVE)" -d $(WGPU)
	touch $@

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

$(LIB): native/gpu.c native/hilen_gpu.h native/render.h native/LICENSE.txt $(WINDOW)/hilen_window.h $(HEADERS) $(WGPU)/lib/libwgpu_native.a Makefile
	mkdir -p $(@D)
	$(CC) -std=c23 -O2 $(FLAGS) -c $< -o target/gpu.o
ifeq ($(SYSTEM),Linux)
	cp $(WGPU)/lib/libwgpu_native.a $@
	$(AR) rcs $@ target/gpu.o
else
	/usr/bin/libtool -static -o $@ target/gpu.o $(WGPU)/lib/libwgpu_native.a
endif
	cp native/hilen_gpu.h native/LICENSE.txt $(@D)/

target/test-metal: tests/metal.m $(LIB) $(WINDOW)/libhilen_window.a
	$(CC) -fobjc-arc $(FLAGS) $^ -o $@

target/test-%: tests/%.c $(LIB) $(WINDOW)/libhilen_window.a
	$(CC) -std=c23 $(FLAGS) $^ $(LDLIBS) -o $@

ifeq ($(SYSTEM),Linux)
check: target/test-pixels
	target/test-pixels < $(SHADER)
else
check: target/test-metal target/test-pixels
	SDL_VIDEO_DRIVER=dummy target/test-metal < $(SHADER)
	target/test-pixels < $(SHADER)
endif

.PHONY: package-ios package-ios-simulator
package-ios:
	$(MAKE) ios-archive IOS_TARGET=ios IOS_SDK=iphoneos ZIP=wgpu-ios-aarch64-release.zip SHA256=e36c9913b9e5095a530fa9121c50b16a4e3dd020e1eebf601f2f47ce24d56941
package-ios-simulator:
	$(MAKE) ios-archive IOS_TARGET=ios-simulator IOS_SDK=iphonesimulator IOS_SUFFIX=-simulator ZIP=wgpu-ios-aarch64-simulator-release.zip SHA256=750e706765bef3744313745194774d095c916fc21d2a0e7d4d7b0bc4d0c92789

ifdef IOS_TARGET
IOS_DIR = target/$(IOS_TARGET)
IOS_WINDOW = ../window/target/$(IOS_TARGET)
.PHONY: ios-archive
ios-archive: $(IOS_DIR)/libhilen_gpu.a
$(IOS_DIR)/libhilen_gpu.a: native/gpu.c native/hilen_gpu.h native/render.h native/LICENSE.txt $(IOS_WINDOW)/hilen_window.h $(WGPU)/lib/libwgpu_native.a Makefile
	mkdir -p $(@D)
	xcrun --sdk $(IOS_SDK) clang -target arm64-apple-ios16.0$(IOS_SUFFIX) -std=c23 -O2 -I$(WGPU)/include -I$(IOS_WINDOW) -c $< -o $(@D)/gpu.o
	/usr/bin/libtool -static -o $@ $(@D)/gpu.o $(WGPU)/lib/libwgpu_native.a
	cp native/hilen_gpu.h native/LICENSE.txt $(@D)/
endif
