#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
# GRAPHICS is a list of directories containing graphics files
# GFXBUILD is the directory where converted graphics files will be placed
#   If set to $(BUILD), it will statically link in the converted
#   files as if they were data files.
#
# NO_SMDH: if set to anything, no SMDH file is generated.
# ROMFS is the directory which contains the RomFS, relative to the Makefile (Optional)
# APP_TITLE is the name of the app stored in the SMDH file (Optional)
# APP_DESCRIPTION is the description of the app stored in the SMDH file (Optional)
# APP_AUTHOR is the author of the app stored in the SMDH file (Optional)
# ICON is the filename of the icon (.png), relative to the project folder.
#   If not set, it attempts to use one of the following (in this order):
#     - <Project name>.png
#     - icon.png
#     - <libctru folder>/default_icon.png
#---------------------------------------------------------------------------------
TARGET		:=	uae3DSng
BUILD		:=	build
# Explicit directory list (not `find`): every .c/.cpp/.s in these directories is built, except EXCLUDE_FILES below.
SOURCES		:=	src src/3ds src/3ds/lhasa src/gp2x src/gp2x/menu src/m68k src/m68k/fame
DATA		:=	data
META		:=	meta
# UAE3DS_SDL/include/SDL: uae4all2 uses both <SDL.h> and <SDL/SDL.h> style includes
INCLUDES	:=	$(SOURCES) src/include UAE3DS_SDL/include/SDL
GRAPHICS	:=	gfx
GFXBUILD	:=	$(BUILD)
ROMFS		:=	romfs
APP_TITLE	:=	uae3DSng
APP_DESCRIPTION	:=	Amiga 500/1200 emulator
APP_AUTHOR	:=	badda71
ICON		:=	icon.png

VERSION_MAJOR :=	1
VERSION_MINOR :=	0
VERSION_MICRO :=	0

ifeq ($(VERSION_MICRO),0)
	VERSION	:=	$(VERSION_MAJOR).$(VERSION_MINOR)
else
	VERSION	:=	$(VERSION_MAJOR).$(VERSION_MINOR).$(VERSION_MICRO)
endif

# CIA Build options
PRODUCT_CODE	:=	CTR-P-UANG
UNIQUE_ID		:=	0x049645
CPU_SPEED		:=	804MHz
ENABLE_L2_CACHE :=	true
SYSTEM_MODE_EXT :=	124MB
BANNER_AUDIO	:=	$(TOPDIR)/$(META)/audio.wav
# spinning 3D banner (.cgfx; the HOME menu rotates it). banner.png (a static image) also works: bannertool then gets -i instead of -ci
BANNER_IMAGE	:=	$(TOPDIR)/$(META)/banner.cgfx
LOGO			:=	$(TOPDIR)/$(META)/logo.lz11
FONT			:=	$(TOPDIR)/$(META)/picopixel.ttf

ifeq (, $(shell which gm))
	MKICOPNG := cp -f
else
	MKICOPNG := gm convert -fill white -font $(FONT)\
		-draw "font-size 8;text 1,47 'v$(VERSION)';"
endif


#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------

#---------------------------------------------------------------------------------
# uae4all2 feature switches (mirrors the Switch/Vita CMake build, minus SDL2/NEON/64bit)
#  - FAME 68k core (C version, famec.cpp); no NEON (USE_ARMNEON/USE_ARMV7 stay undefined)
#  - GP2X+PANDORA select the gp2x text-menu code path that the Vita/Switch ports use
#---------------------------------------------------------------------------------
UAE_HOME	:= sdmc:/3ds/uae3DSng
UAE_DEFS	:= -DGP2X -DPANDORA -DUSE_SDL -DUSE_AUTOCONFIG -DUSE_ZFILE -DUSE_FAME_CORE -DWITH_TESTMODE \
	-DUSE_UNDERSCORE -DSHM_SUPPORT_LINKS=0 \
	-DUNALIGNED_PROFITABLE -DOPTIMIZED_FLAGS -DOS_WITHOUT_MEMORY_MANAGEMENT \
	-DROM_PATH_PREFIX=\"$(UAE_HOME)/roms/\" -DDATA_PREFIX=\"romfs:/data/\" \
	-DSAVE_PREFIX=\"$(UAE_HOME)/saves/\" -DTHUMB_PREFIX=\"$(UAE_HOME)/thumbs/\" \
	-DTMP_PREFIX=\"$(UAE_HOME)/tmp/\" \
	-DVERSION_MAJOR=\"$(VERSION_MAJOR)\" -DVERSION_MINOR=\"$(VERSION_MINOR)\"

ARCH		:=	-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

# 68k core build options (`make clean` when you switch):
#  CORE_OPT=-Os    optimization level of famec.cpp only (the rest keeps OPT). Default in release builds: -Os (measured on the device:
#                  as fast as -O2 and about 1 % faster than -O3, with 60 % less code); `CORE_OPT=-O3` or `CORE_OPT=` (empty) = the
#                  core gets OPT like everything else. The dev build (`make`, -O0) never overrides it.
#  FASTMEM=1       byte/word memory accesses of the FAME core are done inline (-DFAME_INLINE_MEM, see famec.cpp): bigger code,
#                  no measurable gain on the device, off.
# Both are named in the log banner of a DIAG=1 build.
ifeq ($(MAKECMDGOALS),release)
CORE_OPT ?= -Os
endif
CORE_FLAVOR :=
ifneq ($(strip $(FASTMEM)),)
	UAE_DEFS += -DFAME_INLINE_MEM
	CORE_FLAVOR := $(CORE_FLAVOR)+fastmem
endif
ifneq ($(strip $(CORE_OPT)),)
	CORE_FLAVOR := $(CORE_FLAVOR)+core$(strip $(CORE_OPT))
famec.opp: CXXFLAGS += $(CORE_OPT)
endif

# DRAWTHREAD: the picture is drawn on a second core of a New 3DS while the frame is emulated (-DDRAWTHREAD3DS, src/3ds/drawthread.h).
# On by default in release builds (measured on a New 3DS: Alien Breed 2 and Aladdin 42-45 -> 50 fps); `make release DRAWTHREAD=0` (or
# `DRAWTHREAD=` empty) builds the old single-threaded drawing. On an Old 3DS the thread never starts, nothing changes there. The dev build
# (`make`, -O0) stays single-threaded unless you pass DRAWTHREAD=1. `make clean` when you switch.
ifeq ($(MAKECMDGOALS),release)
DRAWTHREAD ?= 1
endif
ifneq ($(filter-out 0,$(strip $(DRAWTHREAD))),)
	UAE_DEFS += -DDRAWTHREAD3DS
	CORE_FLAVOR := $(CORE_FLAVOR)+drawthread
endif

# LTO: link-time optimization of the whole program (-flto), so the compiler can also inline and optimize across source files. On by
# default in release builds; `make release LTO=0` (or `LTO=` empty) builds without it. Each source file keeps its own optimization
# level (famec.cpp stays at CORE_OPT). The dev build (`make`) never uses it. `make clean` when you switch.
LTO_CFLAGS :=
LTO_LDFLAGS :=
ifeq ($(MAKECMDGOALS),release)
LTO ?= 1
ifneq ($(filter-out 0,$(strip $(LTO))),)
	LTO_CFLAGS := -flto=auto
	# with LTO the code is generated in the link step, so that step gets the code generation options of the compile step again
	LTO_LDFLAGS = $(LTO_CFLAGS) $(OPT) -mword-relocations -ffunction-sections -fdata-sections -fomit-frame-pointer -ffast-math -fno-exceptions
	CORE_FLAVOR := $(CORE_FLAVOR)+lto
endif
endif

# PGO: profile-guided optimization, in two steps (`make clean` before each; both with the same sources and the same toolchain):
#  PGO=generate  training build: counts how often each branch runs and writes sdmc:/3ds/uae3DSng/uae3DSng.pgo when the app is quit
#                (src/3ds/pgo3ds.cpp). Clearly slower than a normal build.
#  PGO=use       optimizes with the profile in pgo/*.gcda, which `tools/pgo_unpack.py uae3DSng.pgo` makes from that file.
# Release builds only; off by default. Value profiling stays off (-fno-profile-values): its library code is prebuilt without -mtp=soft,
# reads the thread pointer register and crashed the New 3DS (data abort on the drawing thread).
PGO_CFLAGS :=
PGO_LDFLAGS :=
VERSION3DS_SUFFIX :=
ifeq ($(MAKECMDGOALS),release)
ifneq ($(strip $(PGO)),)
ifeq ($(strip $(PGO)),generate)
	PGO_CFLAGS := -fprofile-generate -fno-profile-values -fprofile-info-section=pgo_info
	PGO_LDFLAGS := -fprofile-generate -fno-profile-values
	UAE_DEFS += -DPGO_GENERATE3DS
	CORE_FLAVOR := $(CORE_FLAVOR)+pgo-training
else ifeq ($(strip $(PGO)),use)
	# partial-training: code the training never ran is optimized as usual instead of for size; correction: two cores count without locks
	# a function that differs from the training build only loses its profile; GCC 16 makes that an error by default
	PGO_CFLAGS := -fprofile-use -fno-profile-values -fprofile-partial-training -fprofile-correction -Wno-error=coverage-mismatch
	PGO_LDFLAGS := -fprofile-use -fno-profile-values
	CORE_FLAVOR := $(CORE_FLAVOR)+pgo
	# shown in the menu title, to tell the build apart from a plain release
	VERSION3DS_SUFFIX := -PGO
else
$(error PGO must be generate or use)
endif
endif
endif

# Diagnostics (log file on the SD card, crash dumps, speed lines, AllocMem trace, ... see DEBUG_CHANGES.md) are compiled in
# when DIAG3DS is defined: always in the dev build (`make`), and in `make release DIAG=1` (optimized, for bug reports).
# A plain `make release` is the clean release build: none of that code is built. Run `make clean` when you switch.
# OPT: optimization level of the release build (`make release OPT=-O2` to compare -O2 with -O3 on the device)
OPT ?= -O3
ifeq ($(MAKECMDGOALS),release)
	MORECFLAGS := $(OPT) -DOPT_LEVEL3DS=\"$(OPT)$(CORE_FLAVOR)\"
  ifneq ($(strip $(DIAG)),)
	DIAG_DEFS := -DDIAG3DS
  endif
else
	MORECFLAGS := -O0 -ggdb
	DIAG_DEFS := -DDIAG3DS
endif

# The uae4all2 sources are full of harmless -Wall findings (unused variables/functions/labels, misleading indentation, missing
# parentheses, '/*' in comments, ...) that bury the few warnings that matter (-Wuninitialized, -Wreturn-type, ...). Those
# categories are switched off; everything else stays on.
QUIET_WARNINGS := -Wno-unused-variable -Wno-unused-function -Wno-unused-but-set-variable -Wno-unused-label \
	-Wno-misleading-indentation -Wno-parentheses -Wno-comment -Wno-address -Wno-int-in-bool-context

COMMON_CFLAGS := -fpermissive -Wno-write-strings -fdata-sections -Wno-sign-compare -fno-exceptions -Wall -Wno-format -Wno-switch $(QUIET_WARNINGS) -mword-relocations -fomit-frame-pointer -ffunction-sections -ffast-math $(ARCH) $(MORECFLAGS) $(LTO_CFLAGS) $(PGO_CFLAGS) $(INCLUDE) -DARM11 -D_3DS -D__3DS__ -DVERSION3DS=\"$(VERSION)$(VERSION3DS_SUFFIX)\" $(UAE_DEFS) $(DIAG_DEFS)

CFLAGS		:= $(COMMON_CFLAGS) -std=gnu11 -Wno-discarded-qualifiers
CXXFLAGS	:= $(COMMON_CFLAGS) -fno-rtti -std=gnu++11
# the code that writes the profile is not profiled itself
pgo3ds.opp: CXXFLAGS := $(filter-out -fprofile%,$(CXXFLAGS))

ASFLAGS		:=	-g $(ARCH)
LDFLAGS		=	-specs=3dsx.specs -g $(ARCH) $(LTO_LDFLAGS) $(PGO_LDFLAGS) -Wl,-Map,$(notdir $*.map)

SUBLIBS		:=  UAE3DS_SDL

# SDL_gfx: rotozoom for savestate thumbnails (menu_savestates.cpp); SDL_image: PNG/JPG loading
LIBS		:=	-lSDL_image -lSDL_gfx -lpng -ljpeg -lz -lcitro3d -lctru -lm

#---------------------------------------------------------------------------------
# makerom options (cia build)
#---------------------------------------------------------------------------------

CATEGORY ?= Application
USE_ON_SD ?= true
MEMORY_TYPE ?= Application
SYSTEM_MODE ?= 64MB
SYSTEM_MODE_EXT ?= Legacy
CPU_SPEED ?= 268MHz
ENABLE_L2_CACHE ?= false

COMMON_MAKEROM_FLAGS	:=	-rsf $(TOPDIR)/$(META)/template.rsf -target t -exefslogo -icon icon.icn -banner banner.bnr -major $(VERSION_MAJOR) -minor $(VERSION_MINOR) -micro $(VERSION_MICRO) -DAPP_TITLE="$(APP_TITLE)" -DAPP_PRODUCT_CODE="$(PRODUCT_CODE)" -DAPP_UNIQUE_ID="$(UNIQUE_ID)" -DAPP_SYSTEM_MODE="$(SYSTEM_MODE)" -DAPP_SYSTEM_MODE_EXT="$(SYSTEM_MODE_EXT)" -DAPP_CATEGORY="$(CATEGORY)" -DAPP_USE_ON_SD="$(USE_ON_SD)" -DAPP_MEMORY_TYPE="$(MEMORY_TYPE)" -DAPP_CPU_SPEED="$(CPU_SPEED)" -DAPP_ENABLE_L2_CACHE="$(ENABLE_L2_CACHE)" -DAPP_VERSION_MAJOR="$(VERSION_MAJOR)" -logo "$(LOGO)"

ifneq ("$(wildcard $(TOPDIR)/$(ROMFS))","")
	_3DSXTOOL_FLAGS += --romfs=$(TOPDIR)/$(ROMFS)
	COMMON_MAKEROM_FLAGS += -DAPP_ROMFS="$(TOPDIR)/$(ROMFS)"
endif

ifeq ($(suffix $(BANNER_IMAGE)),.cgfx)
	BANNER_IMAGE_ARG := -ci
else
	BANNER_IMAGE_ARG := -i
endif

ifeq ($(suffix $(BANNER_AUDIO)),.cwav)
	BANNER_AUDIO_ARG := -ca
else
	BANNER_AUDIO_ARG := -a
endif

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:= $(CTRULIB) $(PORTLIBS)

#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------

LIBS	:=	$(addprefix -l,$(SUBLIBS)) $(LIBS)
LIBDIRS	:=	$(addprefix $(TOPDIR)/,$(SUBLIBS)) $(LIBDIRS)

##################################################################################
ifneq ($(BUILD),$(notdir $(CURDIR)))
##################################################################################

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(GRAPHICS),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
PICAFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.v.pica)))
# files in the source dirs that must not be compiled on their own: they are #included by another file
# (filesys_bootrom.cpp by filesys.cpp; the lhasa ones by lh1/lh5/lh7/pm decoders, see src/3ds/lhasa/README-3DS.txt)
EXCLUDE_FILES	:=	filesys_bootrom.cpp lh_new_decoder.c bit_stream_reader.c tree_decode.c pma_common.c
CFILES		:=	$(filter-out $(EXCLUDE_FILES),$(CFILES))
CPPFILES	:=	$(filter-out $(EXCLUDE_FILES),$(CPPFILES))
SFILES		:=	$(filter-out $(EXCLUDE_FILES),$(SFILES))
SHLISTFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.shlist)))
GFXFILES	:=	$(foreach dir,$(GRAPHICS),$(notdir $(wildcard $(dir)/*.t3s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

#---------------------------------------------------------------------------------
# use CXX for linking C++ projects, CC for standard C
#---------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#---------------------------------------------------------------------------------
	export LD	:=	$(CC)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
	export LD	:=	$(CXX)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

#---------------------------------------------------------------------------------
ifeq ($(GFXBUILD),$(BUILD))
#---------------------------------------------------------------------------------
export T3XFILES :=  $(GFXFILES:.t3s=.t3x)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
export ROMFS_T3XFILES	:=	$(patsubst %.t3s, $(GFXBUILD)/%.t3x, $(GFXFILES))
export T3XHFILES		:=	$(patsubst %.t3s, $(BUILD)/%.h, $(GFXFILES))
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

export OFILES_SOURCES 	:=	$(CPPFILES:.cpp=.opp) $(CFILES:.c=.o) $(SFILES:.s=.o)

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES)) \
			$(PICAFILES:.v.pica=.shbin.o) $(SHLISTFILES:.shlist=.shbin.o) \
			$(addsuffix .o,$(T3XFILES))

export OFILES := $(OFILES_BIN) $(OFILES_SOURCES)

export HFILES	:=	$(PICAFILES:.v.pica=_shbin.h) $(SHLISTFILES:.shlist=_shbin.h) \
			$(addsuffix .h,$(subst .,_,$(BINFILES))) \
			$(GFXFILES:.t3s=.h)

export INCLUDE	:=	$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			-I$(CURDIR)/$(BUILD)

# <SDL_image.h> style includes from the portlibs (3ds-sdl_image installs into include/SDL)
export INCLUDE	+=	$(foreach dir,$(PORTLIBS),-I$(dir)/include/SDL)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

export _3DSXDEPS	:=	$(if $(NO_SMDH),,$(OUTPUT).smdh)

ifeq ($(strip $(ICON)),)
	icons := $(wildcard *.png)
	ifneq (,$(findstring $(TARGET).png,$(icons)))
		export APP_ICON := $(TOPDIR)/$(TARGET).png
	else
		ifneq (,$(findstring icon.png,$(icons)))
			export APP_ICON := $(TOPDIR)/icon.png
		endif
	endif
else
	export RAW_ICON := $(TOPDIR)/$(META)/$(ICON)
	export APP_ICON := $(CURDIR)/$(BUILD)/$(ICON)
endif

ifeq ($(strip $(NO_SMDH)),)
	export _3DSXFLAGS += --smdh=$(CURDIR)/$(TARGET).smdh
endif

ifneq ($(ROMFS),)
	export _3DSXFLAGS += --romfs=$(CURDIR)/$(ROMFS)
endif

SUBLIBS_CLEAN := $(SUBLIBS:%=clean-%)

.PHONY: all clean dev release
.PHONY: $(SUBLIBS)
.PHONY: $(SUBLIBS_CLEAN)

#---------------------------------------------------------------------------------
dev: all
release: all

all: $(BUILD) $(GFXBUILD) $(DEPSDIR) $(ROMFS_T3XFILES) $(T3XHFILES)
	@echo building $(APP_TITLE)
	@$(if $(filter release,$(MAKECMDGOALS)),$(if $(strip $(DIAG)),echo "*** NOTE: diagnostics build (DIAG=1) - log file and crash dumps are built in; this is not the clean release.",:),echo "*** NOTE: this is NOT a release build (-O0 -ggdb, about 2-3x slower, diagnostics built in). Use 'make release' (run 'make clean' first if you built without it before).")
	@$(if $(filter use,$(PGO)),cp $(TOPDIR)/pgo/*.gcda $(BUILD)/,:)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile $(MAKECMDGOALS)

$(BUILD):
	@mkdir -p $@

ifneq ($(GFXBUILD),$(BUILD))
$(GFXBUILD):
	@mkdir -p $@
endif

ifneq ($(DEPSDIR),$(BUILD))
$(DEPSDIR):
	@mkdir -p $@
endif

#---------------------------------------------------------------------------------
clean: $(SUBLIBS_CLEAN)
	@echo cleaning $(TARGET) 
	@rm -fr $(BUILD) $(TARGET).3dsx $(TARGET).cia $(OUTPUT).smdh $(TARGET).elf $(GFXBUILD)

$(SUBLIBS_CLEAN):
	@echo cleaning $(@:clean-%=%)
	@$(MAKE) --no-print-directory -C $(@:clean-%=%) clean

#---------------------------------------------------------------------------------
$(GFXBUILD)/%.t3x	$(BUILD)/%.h	:	%.t3s
#---------------------------------------------------------------------------------
	@echo $<
	@tex3ds -i $< -H $(BUILD)/$*.h -d $(DEPSDIR)/$*.d -o $(GFXBUILD)/$*.t3x

##################################################################################
else 
##################################################################################

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
dev: all
release: all

all	:	$(OUTPUT).3dsx $(OUTPUT).cia

$(SUBLIBS):
	@$(MAKE) -C ../$@

$(OUTPUT).3dsx	:	$(OUTPUT).elf $(_3DSXDEPS) $(TOPDIR)/$(ROMFS)

$(OFILES_SOURCES) : $(HFILES)

$(OUTPUT).elf	:	$(OFILES) $(SUBLIBS)

%.opp: %.cpp
	@echo $(notdir $<)
	@$(CXX) -MMD -MP -MF $(DEPSDIR)/$*.d $(CXXFLAGS) -c $< -o $@ $(ERROR_FILTER)

#---------------------------------------------------------------------------------
# cia generation targets
#---------------------------------------------------------------------------------
$(APP_ICON): $(RAW_ICON) $(TOPDIR)/Makefile
	@echo -n generating $@ ...
	@$(MKICOPNG) $< $@ 2>/dev/null || { cp -f $< $@; echo -n " (no version text: gm cannot find its font) ..."; }
	@echo OK

icon.icn: $(APP_ICON)
	@echo -n generating $(notdir $@) ...
	@bannertool makesmdh -s "$(APP_TITLE)" -l "$(APP_TITLE) - $(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i $(APP_ICON) -o $@
	@echo OK

banner.bnr: $(BANNER_IMAGE) $(BANNER_AUDIO)
	@echo -n generating $(notdir $@) ...
	@bannertool makebanner $(BANNER_IMAGE_ARG) $(BANNER_IMAGE) $(BANNER_AUDIO_ARG) $(BANNER_AUDIO) -o $@
	@echo OK

$(OUTPUT).cia: $(OUTPUT).elf banner.bnr icon.icn
	@echo -n building $(notdir $(OUTPUT).cia) ... 
	@makerom -f cia -o $@ -elf $< -DAPP_ENCRYPTED=false $(COMMON_MAKEROM_FLAGS)
	@echo OK

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	%_bin.h :	%.bin
#---------------------------------------------------------------------------------
	@echo $<
	@$(bin2o)

#---------------------------------------------------------------------------------
.PRECIOUS	:	%.t3x
#---------------------------------------------------------------------------------
%.t3x.o	%_t3x.h :	%.t3x
#---------------------------------------------------------------------------------
	@echo $<
	@$(bin2o)

#---------------------------------------------------------------------------------
# rules for assembling GPU shaders
#---------------------------------------------------------------------------------
define shader-as
	$(eval CURBIN := $*.shbin)
	$(eval DEPSFILE := $(DEPSDIR)/$*.shbin.d)
	echo "$(CURBIN).o: $< $1" > $(DEPSFILE)
	echo "extern const u8" `(echo $(CURBIN) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`"_end[];" > `(echo $(CURBIN) | tr . _)`.h
	echo "extern const u8" `(echo $(CURBIN) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`"[];" >> `(echo $(CURBIN) | tr . _)`.h
	echo "extern const u32" `(echo $(CURBIN) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`_size";" >> `(echo $(CURBIN) | tr . _)`.h
	picasso -o $(CURBIN) $1
	bin2s $(CURBIN) | $(AS) -o $*.shbin.o
endef

%.shbin.o %_shbin.h : %.v.pica %.g.pica
	@echo $<
	@$(call shader-as,$^)

%.shbin.o %_shbin.h : %.v.pica
	@echo $<
	@$(call shader-as,$<)

%.shbin.o %_shbin.h : %.shlist
	@echo $<
	@$(call shader-as,$(foreach file,$(shell cat $<),$(dir $<)$(file)))

#---------------------------------------------------------------------------------
%.t3x	%.h	:	%.t3s
#---------------------------------------------------------------------------------
	@echo $<
	@tex3ds -i $< -H $*.h -d $*.d -o $*.t3x

-include $(DEPSDIR)/*.d

##################################################################################
endif
##################################################################################
