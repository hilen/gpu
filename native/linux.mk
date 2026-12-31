SWIFT = target/swift
SWIFT_SRC ?= $(shell nix-build '<nixpkgs>' -A swiftshader.src --no-out-link)
STATIC_DISPLAY ?= ../window/target/static
SERVICES = --redefine-sym dlopen=hl_graphics_service --redefine-sym dlclose=hl_graphics_release \
    --redefine-sym dlerror=hl_graphics_error --redefine-sym dlsym=hl_graphics_function

$(SWIFT)/build.ninja: native/linux.mk
	CC=clang CXX=clang++ cmake -G Ninja -B $(SWIFT) -S "$(SWIFT_SRC)" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
	    -DSWIFTSHADER_BUILD_TESTS=OFF -DSWIFTSHADER_BUILD_BENCHMARKS=OFF -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
	    -DCMAKE_CXX_FLAGS_DEBUG="-O0 -g0" -DCMAKE_C_FLAGS_DEBUG="-O0 -g0"

target/vk.o: $(SWIFT)/build.ninja
	ninja -C $(SWIFT) -j6 vk_swiftshader
	cd $(SWIFT) && ld -r -o ../vk.o src/Vulkan/CMakeFiles/vk_swiftshader.dir/*.o --start-group \
	    src/*/*.a third_party/astc-encoder/*.a third_party/marl/*.a third_party/llvm-*/*.a \
	    third_party/SPIRV-Tools/source/*.a third_party/SPIRV-Tools/source/opt/*.a --end-group --strip-debug

$(BUILD)/services.o: native/linux.c native/linux.mk
	mkdir -p $(@D)
	$(CC) -std=c23 $(OPT) -I$(SWIFT_SRC)/include -c $< -o $@

$(BACKEND_LIB): target/vk.o $(BUILD)/services.o native/linux.mk
	objcopy $(SERVICES) target/vk.o $(BUILD)/vulkan.o
	objcopy $(SERVICES) $(WEBGPU_LIB) $(BUILD)/webgpu.a
	printf "%s\n" "create $@" $(foreach lib,$(BUILD)/webgpu.a $(STATIC_DISPLAY)/libX11-xcb.a $(STATIC_DISPLAY)/libxcb-shm.a,"addlib $(lib)") "save" "end" | $(AR) -M
	$(AR) rcs $@ $(OBJECTS) $(BUILD)/services.o $(BUILD)/vulkan.o
