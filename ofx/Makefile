# Gaaju OpenFX plugin — macOS build (universal), modelled on Resolve's GainPlugin sample.
# Windows and Linux build with CMake instead: see CMakeLists.txt and WINDOWS.md.
#
#   make            build Gaaju.ofx.bundle
#   make test       build and run the CPU + Metal self-test
#   make bench      time each part of the look on a UHD frame
#   make showcase   render the website's pictures with the plugin's own kernel
#   make pkg        build the double-clickable installer into ../dist
#   make install    copy the bundle into /Library/OFX/Plugins (restart Resolve afterwards)

OFX_SDK ?= /Library/Application Support/Blackmagic Design/DaVinci Resolve/Developer/OpenFX

# One version for both platforms: ofx/VERSION
VERSION       := $(shell cat VERSION)
VERSION_MAJOR := $(word 1,$(subst ., ,$(VERSION)))
VERSION_MINOR := $(word 2,$(subst ., ,$(VERSION)))
SDK      = build/sdk
OFX_INC  = $(SDK)/OpenFX-1.4/include
SUP_INC  = $(SDK)/Support/include
SUP_SRC  = $(SDK)/Support/Library

# Without a deployment target the plugin only loads on the macOS it was built on.
MACOS_MIN ?= 11.0
ARCH     = -arch arm64 -arch x86_64 -mmacosx-version-min=$(MACOS_MIN)
CXXFLAGS = -std=c++17 -O2 -fvisibility=hidden $(ARCH) -I$(OFX_INC) -I$(SUP_INC) -Ibuild -Wno-deprecated-declarations \
           -DGAAJU_VERSION_MAJOR=$(VERSION_MAJOR) -DGAAJU_VERSION_MINOR=$(VERSION_MINOR)
LDFLAGS  = -bundle -fvisibility=hidden $(ARCH) -framework Metal -framework Foundation -framework AppKit -framework Cocoa

BUNDLE   = build/Gaaju.ofx.bundle
SUPPORT  = ofxsCore ofxsImageEffect ofxsInteract ofxsLog ofxsMultiThread ofxsParams ofxsProperty ofxsPropertyValidation
SUP_OBJS = $(SUPPORT:%=build/%.o)
OBJS     = build/GaajuPlugin.o build/Profiles.o build/Platform.o build/Mixer.o build/MetalKernel.o build/LensBrowser.o build/LensBrowserModel.o $(SUP_OBJS)

all: $(BUNDLE)

# The SDK lives under a path with spaces, which make cannot handle; link it into build/.
# The link has to exist before make starts looking for sources: make 3.81 (the one macOS
# ships) caches directory listings, so a link created mid-run is invisible to the pattern
# rules and a clean build fails with "No rule to make target build/ofxsCore.o".
# Skipped for clean and install, so `sudo make install` never creates root-owned files.
ifneq ($(if $(MAKECMDGOALS),$(filter-out clean install,$(MAKECMDGOALS)),all),)
  SDK_OK := $(shell test -d "$(OFX_SDK)/Support/Library" && mkdir -p build && ln -sfn "$(OFX_SDK)" $(SDK) && echo yes)
  ifneq ($(SDK_OK),yes)
    $(error OpenFX SDK not found at "$(OFX_SDK)". Install DaVinci Resolve, or pass OFX_SDK=/path/to/OpenFX)
  endif
endif

build:
	mkdir -p build
	ln -sfn "$(OFX_SDK)" $(SDK)

# The Metal path compiles the same LensKernel.h source at runtime; embed it as a raw string.
build/LensKernel.metal.inc: src/LensKernel.h | build
	{ printf 'R"LCK('; cat $<; printf ')LCK"\n'; } > $@

build/MetalKernel.o: src/MetalKernel.mm build/LensKernel.metal.inc src/LensKernel.h | build
	$(CXX) -c $< -o $@ $(CXXFLAGS) -fno-objc-arc

build/LensBrowser.o: src/LensBrowser.mm src/*.h | build
	$(CXX) -c $< -o $@ $(CXXFLAGS) -fobjc-arc

build/GaajuPlugin.o: VERSION

build/%.o: src/%.cpp src/*.h | build
	$(CXX) -c $< -o $@ $(CXXFLAGS)

build/%.o: $(SUP_SRC)/%.cpp | build
	$(CXX) -c $< -o $@ $(CXXFLAGS)

$(BUNDLE): $(OBJS) resources/profiles/*.json resources/Info.plist.in VERSION
	$(CXX) $(OBJS) -o build/Gaaju.ofx $(LDFLAGS)
	mkdir -p $(BUNDLE)/Contents/MacOS $(BUNDLE)/Contents/Resources/profiles
	cp build/Gaaju.ofx $(BUNDLE)/Contents/MacOS/
	sed 's/@VERSION@/$(VERSION)/g' resources/Info.plist.in > $(BUNDLE)/Contents/Info.plist
	cp resources/profiles/*.json $(BUNDLE)/Contents/Resources/profiles/
	cp resources/ATTRIBUTION.txt $(BUNDLE)/Contents/Resources/
	codesign --force --sign - $(BUNDLE)   # ad-hoc: seals the binary and the lens data together

TEST_OBJS = build/Mixer.o build/Profiles.o build/Platform.o build/MetalKernel.o build/LensBrowser.o build/LensBrowserModel.o

build/selftest: tests/selftest.cpp $(TEST_OBJS) src/*.h | build
	$(CXX) tests/selftest.cpp $(TEST_OBJS) -o $@ $(CXXFLAGS) -framework Metal -framework Foundation -framework Cocoa

test: build/selftest $(BUNDLE)
	GAAJU_PROFILES=$(BUNDLE)/Contents/Resources/profiles ./build/selftest build

# Cost of each part of the look on a UHD frame (GPU time)
build/bench: tests/bench.cpp $(TEST_OBJS) src/*.h | build
	$(CXX) tests/bench.cpp $(TEST_OBJS) -o $@ $(CXXFLAGS) -framework Metal -framework Foundation -framework Cocoa

bench: build/bench $(BUNDLE)
	GAAJU_PROFILES=$(BUNDLE)/Contents/Resources/profiles ./build/bench

# The pictures on the website, rendered by the plugin's own kernel into build/showcase/*.ppm
build/showcase-tool: tests/showcase.cpp $(TEST_OBJS) src/*.h | build
	$(CXX) tests/showcase.cpp $(TEST_OBJS) -o $@ $(CXXFLAGS) -framework Metal -framework Foundation -framework Cocoa

showcase: build/showcase-tool $(BUNDLE)
	mkdir -p build/showcase
	GAAJU_PROFILES=$(BUNDLE)/Contents/Resources/profiles ./build/showcase-tool build/showcase

# Deliberately not depending on $(BUNDLE): under sudo that would rebuild files as root.
install:
	@test -d $(BUNDLE) || { echo "Run make first (without sudo)"; exit 1; }
	rm -rf /Library/OFX/Plugins/Gaaju.ofx.bundle
	cp -R $(BUNDLE) /Library/OFX/Plugins/

clean:
	rm -rf build

# Double-clickable installer for sharing: installs into /Library/OFX/Plugins, no Terminal needed.
PKG     = ../dist/Gaaju-$(VERSION)-mac-universal.pkg

pkg: $(BUNDLE)
	rm -rf build/pkgroot && mkdir -p build/pkgroot ../dist
	cp -R $(BUNDLE) build/pkgroot/
	pkgbuild --analyze --root build/pkgroot build/component.plist
	plutil -replace 0.BundleIsRelocatable -bool NO build/component.plist
	pkgbuild --root build/pkgroot --component-plist build/component.plist \
	         --identifier io.github.sreenivas1323.gaaju --version $(VERSION) \
	         --install-location /Library/OFX/Plugins build/Gaaju-component.pkg
	productbuild --package build/Gaaju-component.pkg --identifier io.github.sreenivas1323.gaaju.installer \
	             --version $(VERSION) $(PKG)

.PHONY: all test bench showcase install clean pkg
