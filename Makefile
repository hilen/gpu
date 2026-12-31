VERSION = v29.0.1.1
GPU_BACKEND ?= $(if $(filter Darwin,$(SYSTEM)),dawn,wgpu-native)
OPT ?= -O2
BUILD_TYPE ?= Release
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
LDLIBS += -Wl,-Bstatic -lstdc++ -Wl,-Bdynamic -pthread -lm
else ifeq ($(SYSTEM),Darwin)
ZIP = wgpu-macos-aarch64-release.zip
SHA256 = a5797a37b1adf720bcd5dcffb291edbbd5b7b14be0a3874c28e6393a655a7a3e
else
$(error Unsupported system $(SYSTEM). On Windows use windows.ps1)
endif
WGPU = target/wgpu-$(VERSION)/$(basename $(ZIP))
ARCHIVE = $(or $(WGPU_ZIP),$(WGPU)/$(ZIP))
WINDOW ?= ../window/target/package
REGISTRY = https://libs.hilen.dev/window/0.3.0
LIB = target/package/libhilen_gpu.a
ifeq ($(GPU_BACKEND),dawn)
ifneq ($(SYSTEM)-$(ARCH),Darwin-arm64)
$(error Dawn requires macOS ARM64)
endif
DAWN_RELEASE = v20261223.164059
DAWN_REVISION = 5f44e9a4bbf8a56a2829486be47347f532fe0df6
DAWN = target/dawn/$(DAWN_REVISION)
DAWN_HEADERS = Dawn-$(DAWN_REVISION)-macos-latest-Release
DAWN_FRAMEWORK = dawn-apple-$(DAWN_REVISION).xcframework
DAWN_HEADER = $(DAWN)/$(DAWN_HEADERS)/include/dawn/webgpu.h
DAWN_LICENSE = $(DAWN)/LICENSE.txt
WEBGPU_LIB = $(DAWN)/libwebgpu_dawn.a
BACKEND_REVISION = $(DAWN_REVISION)
BACKEND_KEY = dawn-$(DAWN_REVISION)-xcframework
WEBGPU_FLAGS = -DHILEN_GPU_DAWN -I$(DAWN)/$(DAWN_HEADERS)/include
else ifeq ($(GPU_BACKEND),wgpu-native)
WEBGPU_LIB = $(WGPU)/lib/libwgpu_native.a
BACKEND_REVISION = $(VERSION)
BACKEND_KEY = wgpu-native-$(VERSION)
WEBGPU_FLAGS = -I$(WGPU)/include
else
$(error Unsupported GPU_BACKEND $(GPU_BACKEND))
endif
BUILD = target/$(SYSTEM)-$(ARCH)/$(BACKEND_KEY)
BACKEND_LIB = $(BUILD)/libhilen_gpu.a
OBJECTS = $(BUILD)/gpu.o $(BUILD)/paint.o
FLAGS = -Inative $(WEBGPU_FLAGS) -I$(WINDOW)
FLAGS += -DHILEN_GPU_BACKEND='"$(GPU_BACKEND)"' -DHILEN_GPU_REVISION='"$(BACKEND_REVISION)"'
SHADER = examples/triangle/triangle.wgsl

.PHONY: package check
package: $(BACKEND_LIB) $(DAWN_LICENSE)
	mkdir -p $(dir $(LIB))
	cmp -s $(BACKEND_LIB) $(LIB) || cp $(BACKEND_LIB) $(LIB)
	cp native/hilen_gpu.h $(dir $(LIB))
	cat native/LICENSE.txt $(DAWN_LICENSE) > $(dir $(LIB))LICENSE.txt

ifeq ($(GPU_BACKEND),dawn)
DAWN_RELEASE_URL = https://github.com/google/dawn/releases/download/$(DAWN_RELEASE)
DAWN_ARCHIVE = $(DAWN)/$(DAWN_FRAMEWORK).tar.gz
DAWN_MAC_ARCHIVE = $(DAWN_FRAMEWORK)/macos-arm64_x86_64/libwebgpu_dawn.a

$(DAWN_ARCHIVE):
	mkdir -p $(DAWN)
	curl -fsSL --retry 2 -o $@.part $(DAWN_RELEASE_URL)/$(DAWN_FRAMEWORK).tar.gz
	printf '%s  %s\n' 4495c00d320fa7f416c87c4bb1eae7bd046892ad981daf6ddd3485223ec89357 $@.part | shasum -a 256 -c -
	mv $@.part $@

$(WEBGPU_LIB): $(DAWN_ARCHIVE)
	tar xf $< -C $(DAWN) $(DAWN_MAC_ARCHIVE)
	lipo -thin arm64 $(DAWN)/$(DAWN_MAC_ARCHIVE) -output $@.part
	mv $@.part $@
	rm $(DAWN)/$(DAWN_MAC_ARCHIVE)

$(DAWN_HEADER):
	mkdir -p $(DAWN)
	curl -fsSL --retry 2 -o $(DAWN)/headers.tar.gz.part $(DAWN_RELEASE_URL)/$(DAWN_HEADERS).tar.gz
	printf '%s  %s\n' 984be03516fc108935e657d6dbdf998e9183c2317ebc526a50df4afd0c33dfb2 $(DAWN)/headers.tar.gz.part | shasum -a 256 -c -
	tar xf $(DAWN)/headers.tar.gz.part -C $(DAWN) $(DAWN_HEADERS)/include
	rm $(DAWN)/headers.tar.gz.part
	touch $@

$(DAWN_LICENSE):
	mkdir -p $(DAWN)
	curl -fsSL --retry 2 -o $@.part https://raw.githubusercontent.com/google/dawn/$(DAWN_REVISION)/LICENSE
	printf '%s  %s\n' 1c43dfd13b306e5bac47839ea90cd1882249a75c92963ade400d4c1165e42228 $@.part | shasum -a 256 -c -
	mv $@.part $@
endif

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

$(BUILD)/%.o: native/%.c native/hilen_gpu.h native/render.h $(WINDOW)/hilen_window.h $(HEADERS) $(WEBGPU_LIB) $(DAWN_HEADER) Makefile
	mkdir -p $(@D)
	$(CC) -std=c23 $(OPT) $(FLAGS) -c $< -o $@

$(BACKEND_LIB): $(OBJECTS) $(WEBGPU_LIB)
ifeq ($(SYSTEM),Linux)
include native/linux.mk
else
	/usr/bin/libtool -static -o $@ $^
	$(AR) -d $@ DynamicLib.cpp.o
endif
$(BUILD)/test-metal: tests/metal.m $(BACKEND_LIB) $(WINDOW)/libhilen_window.a
	$(CC) -fobjc-arc $(FLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/test-%: tests/%.c $(BACKEND_LIB) $(WINDOW)/libhilen_window.a
	$(CC) -std=c23 $(FLAGS) $^ $(LDLIBS) -o $@

ifeq ($(SYSTEM),Linux)
check: $(BUILD)/test-pixels
	$(BUILD)/test-pixels < $(SHADER)
else
check: $(BUILD)/test-metal $(BUILD)/test-pixels
	SDL_VIDEO_DRIVER=dummy $(BUILD)/test-metal < $(SHADER)
	$(BUILD)/test-pixels < $(SHADER)
endif

.PHONY: clang-format-config
clang-format-config:
	git submodule update --init -- tooling
	$(MAKE) -f tooling/clang-format.mk clang-format-config

.PHONY: package-ios package-ios-simulator
package-ios:
	$(MAKE) ios-archive IOS_TARGET=ios IOS_SDK=iphoneos ZIP=wgpu-ios-aarch64-release.zip SHA256=e36c9913b9e5095a530fa9121c50b16a4e3dd020e1eebf601f2f47ce24d56941
package-ios-simulator:
	$(MAKE) ios-archive IOS_TARGET=ios-simulator IOS_SDK=iphonesimulator IOS_SUFFIX=-simulator ZIP=wgpu-ios-aarch64-simulator-release.zip SHA256=750e706765bef3744313745194774d095c916fc21d2a0e7d4d7b0bc4d0c92789

ifdef IOS_TARGET
IOS_DIR = target/$(IOS_TARGET)
IOS_WINDOW = ../window/target/$(IOS_TARGET)
IOS_BUILD = $(IOS_DIR)/$(BACKEND_KEY)
ifeq ($(GPU_BACKEND),dawn)
IOS_DAWN_SLICE = $(if $(IOS_SUFFIX),ios-arm64_x86_64-simulator,ios-arm64)
IOS_DAWN_ARCHIVE = $(DAWN_FRAMEWORK)/$(IOS_DAWN_SLICE)/libwebgpu_dawn.a
IOS_BACKEND = $(IOS_BUILD)/libwebgpu_dawn.a

$(IOS_BACKEND): $(DAWN_ARCHIVE)
	mkdir -p $(@D)
	tar -xOf $< $(IOS_DAWN_ARCHIVE) > $@.universal
ifeq ($(IOS_SUFFIX),-simulator)
	lipo -thin arm64 $@.universal -output $@.part
	mv $@.part $@
	rm $@.universal
else
	mv $@.universal $@
endif
else
IOS_BACKEND = $(WGPU)/lib/libwgpu_native.a
endif

.PHONY: ios-archive
ios-archive: $(IOS_BUILD)/libhilen_gpu.a $(DAWN_LICENSE)
	cmp -s $< $(IOS_DIR)/libhilen_gpu.a || cp $< $(IOS_DIR)/libhilen_gpu.a
	cp native/hilen_gpu.h $(IOS_DIR)/
	cat native/LICENSE.txt $(DAWN_LICENSE) > $(IOS_DIR)/LICENSE.txt

$(IOS_BUILD)/%.o: native/%.c native/hilen_gpu.h native/render.h $(IOS_WINDOW)/hilen_window.h $(IOS_BACKEND) $(DAWN_HEADER) Makefile
	mkdir -p $(@D)
	xcrun --sdk $(IOS_SDK) clang -target arm64-apple-ios16.0$(IOS_SUFFIX) -std=c23 $(OPT) $(WEBGPU_FLAGS) -I$(IOS_WINDOW) -c $< -o $@

$(IOS_BUILD)/libhilen_gpu.a: $(IOS_BUILD)/gpu.o $(IOS_BUILD)/paint.o $(IOS_BACKEND)
	/usr/bin/libtool -static -o $@ $^
	$(AR) -d $@ DynamicLib.cpp.o
endif

ANDROID = target/android
ANDROID_BIN = $(ANDROID_NDK_HOME)/toolchains/llvm/prebuilt/darwin-x86_64/bin
ANDROID_DAWN = dawn-android-$(DAWN_REVISION)
ANDROID_FLAGS = $(WEBGPU_FLAGS) -I../window/native -std=c23 $(OPT) -fPIC

$(ANDROID)/$(ANDROID_DAWN)/arm64-v8a/libwebgpu_dawn.a:
	mkdir -p $(ANDROID)
	curl -fsSL --retry 2 -o $(ANDROID)/dawn.tar.gz $(DAWN_RELEASE_URL)/$(ANDROID_DAWN).tar.gz
	printf '%s  %s\n' f95665585811d3d9fc72b3a89cdd7d9e76d911de953f687d298a736dc052c241 $(ANDROID)/dawn.tar.gz | shasum -a 256 -c -
	tar xf $(ANDROID)/dawn.tar.gz -C $(ANDROID) $(ANDROID_DAWN)/arm64-v8a/libwebgpu_dawn.a
	touch $@

$(ANDROID)/DynamicLib.h: Makefile
	mkdir -p $(ANDROID)
	curl -fsSL --retry 2 -o $@.source https://raw.githubusercontent.com/google/dawn/$(DAWN_REVISION)/src/dawn/common/DynamicLib.h
	printf '%s  %s\n' 9f2cc9ee99bcf18a2f4d5b6541f825f72fb9d270a3d179ac6cabd7b24d7dfae1 $@.source | shasum -a 256 -c -
	sed -e '/^#include "/d' -e 's/DAWN_PLATFORM_IS(WIN[^)]*)/0/g' -e 's/DAWN_PLATFORM_IS(POSIX)/1/g' -e 's/RAW_PTR_EXCLUSION //g' -e 's/DAWN_ASSERT/assert/g' $@.source > $@

.PHONY: package-android
package-android: $(ANDROID)/libhilen_gpu.a

$(ANDROID)/libhilen_gpu.a: $(ANDROID)/$(ANDROID_DAWN)/arm64-v8a/libwebgpu_dawn.a $(ANDROID)/DynamicLib.h $(DAWN_HEADER) native/android.cpp native/gpu.c native/paint.c native/render.h native/hilen_gpu.h ../window/native/hilen_window.h
	$(ANDROID_BIN)/aarch64-linux-android35-clang++ -std=c++20 $(OPT) -fPIC -include cassert -I$(ANDROID) -c native/android.cpp -o $(ANDROID)/services.o
	$(ANDROID_BIN)/aarch64-linux-android35-clang $(ANDROID_FLAGS) -c native/gpu.c -o $(ANDROID)/gpu.o
	$(ANDROID_BIN)/aarch64-linux-android35-clang $(ANDROID_FLAGS) -c native/paint.c -o $(ANDROID)/paint.o
	cp $< $@.part
	$(ANDROID_BIN)/llvm-ar d $@.part DynamicLib.cpp.o
	$(ANDROID_BIN)/llvm-ar rcs $@.part $(ANDROID)/services.o $(ANDROID)/gpu.o $(ANDROID)/paint.o
	mv $@.part $@

include native/windows.mk
