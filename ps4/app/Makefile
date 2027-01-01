# Nightjar for PS4. Run ../build.sh and ../scripts/build-deps.sh first, or `make` in ps4/.
TOOLCHAIN := $(OO_PS4_TOOLCHAIN)
TOOLS     := $(TOOLCHAIN)/bin/linux
# PkgTool is a .NET program; this spares it the system's ICU library.
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT := 1
TITLE      := Nightjar
VERSION    := 1.08
TITLE_ID   := NJAR00001
CONTENT_ID := IV0000-NJAR00001_00-NIGHTJARPS400000

OUT    := ../build/app
ENGINE ?= ../engine/target/x86_64-unknown-freebsd/release/libnightjar_ps4.a
DEPS   := ../deps

CFLAGS := -DVERSION=\"$(VERSION)\" --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -march=btver2 -O2 -Wall \
          -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include -I../engine/include -I$(DEPS)/include
LDFLAGS := -m elf_x86_64 -pie --script link.x --eh-frame-hdr -L$(TOOLCHAIN)/lib -L$(DEPS)/lib \
           --wrap=getaddrinfo --wrap=socket --wrap=socketpair --wrap=_umtx_op \
           --wrap=stat --wrap=lstat --wrap=fstat \
           --wrap=connect --wrap=bind --wrap=setsockopt --wrap=getsockopt --wrap=poll --wrap=fcntl --wrap=ioctl --wrap=open \
           --wrap=getsockname --wrap=getpeername --wrap=shutdown --wrap=select --wrap=send --wrap=recv \
           --wrap=sendto --wrap=recvfrom --wrap=sendmsg --wrap=recvmsg --wrap=pthread_create \
           --wrap=pthread_attr_setstacksize --wrap=read --wrap=write \
           --wrap=writev --wrap=close --wrap=sysctl --wrap=clock_nanosleep --wrap=listen
# libkernel comes before the C library so that system calls are the console's own.
LIBS := $(ENGINE) -lavcodec -lswscale -lavutil -lopus -lkernel -lSceSysmodule -lc -lunwind -lclang_rt.builtins-x86_64 \
        -lSceNet -lSceVideoOut -lSceAudioOut -lScePad -lSceUserService -lSceSystemService

OBJS := $(patsubst %.c,$(OUT)/%.o,$(wildcard *.c)) $(OUT)/assets.o
MODULES := sce_module/libc.prx sce_module/libSceFios2.prx
FILES := eboot.bin sce_sys/param.sfo sce_sys/icon0.png sce_sys/pic1.png sce_sys/about/right.sprx $(MODULES)

all: $(OUT)/$(CONTENT_ID).pkg

$(OUT)/%.o: %.c app.h ../engine/include/nightjar_ps4.h Makefile
	@mkdir -p $(OUT)
	clang $(CFLAGS) -c -o $@ $<

$(OUT)/assets.o: assets.S assets/font.bin assets/logo_small.bin assets/logo_big.bin
	@mkdir -p $(OUT)
	clang $(CFLAGS) -c -o $@ $<

$(OUT)/nightjar.elf: $(OBJS) $(ENGINE) link.x
	ld.lld $(LDFLAGS) $(TOOLCHAIN)/lib/crt1.o $(OBJS) $(LIBS) -o $@

# The package tools take paths relative to the folder they pack.
$(OUT)/$(CONTENT_ID).pkg: $(OUT)/nightjar.elf icon0.png pic1.png
	rm -rf $(OUT)/pkg && mkdir -p $(OUT)/pkg/sce_sys/about $(OUT)/pkg/sce_module
	$(TOOLS)/create-fself -in=$< -out=$(OUT)/nightjar.oelf --eboot $(OUT)/pkg/eboot.bin --paid 0x3800000000000011
	cp icon0.png pic1.png $(OUT)/pkg/sce_sys/
	cp $(TOOLCHAIN)/samples/hello_world/sce_sys/about/right.sprx $(OUT)/pkg/sce_sys/about/
	cp $(addprefix $(TOOLCHAIN)/samples/hello_world/,$(MODULES)) $(OUT)/pkg/sce_module/
	cd $(OUT)/pkg && \
	sfo() { $(TOOLS)/PkgTool.Core sfo_setentry sce_sys/param.sfo "$$1" --type "$$2" --maxsize "$$3" --value "$$4"; } && \
	$(TOOLS)/PkgTool.Core sfo_new sce_sys/param.sfo && \
	sfo APP_TYPE Integer 4 1 && sfo APP_VER Utf8 8 $(VERSION) && sfo ATTRIBUTE Integer 4 0 && \
	sfo CATEGORY Utf8 4 gd && sfo CONTENT_ID Utf8 48 $(CONTENT_ID) && sfo DOWNLOAD_DATA_SIZE Integer 4 0 && \
	sfo SYSTEM_VER Integer 4 0 && sfo TITLE Utf8 128 $(TITLE) && sfo TITLE_ID Utf8 12 $(TITLE_ID) && \
	sfo VERSION Utf8 8 $(VERSION) && \
	$(TOOLS)/create-gp4 -out pkg.gp4 --content-id=$(CONTENT_ID) --files "$(FILES)" && \
	$(TOOLS)/PkgTool.Core pkg_build pkg.gp4 ..

clean:
	rm -rf $(OUT)
