# `make` here builds the whole PS4 package. Needs OO_PS4_TOOLCHAIN (see README.md).
all: deps/lib/libopus.a
	./build.sh
	$(MAKE) -C app

deps/lib/libopus.a:
	./scripts/build-deps.sh

.PHONY: all
