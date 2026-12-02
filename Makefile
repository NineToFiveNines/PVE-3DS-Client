# SPDX-License-Identifier: MIT
# Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
.SUFFIXES:

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

FLAVOR ?= official
ifeq ($(FLAVOR),official)
include $(TOPDIR)/app.conf
else
include $(TOPDIR)/assets/$(FLAVOR)/app.conf
endif

TARGET		:=	$(NAME)
BUILD		:=	build-$(FLAVOR)
SOURCES		:=	source source/core source/plat source/ui source/third_party/quirc $(EXTRA_SOURCES)
DATA		:=
INCLUDES	:=	source source/core source/plat source/ui
GFXBUILD	:=	$(BUILD)
ROMFS		:=	romfs

APP_VERSION	:=	$(shell grep -o 'APP_VERSION  *"[0-9.]*"' $(TOPDIR)/source/config.h | grep -o '[0-9][0-9.]*')

ARCH	:=	-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS	:=	-g -Wall -Wextra -O2 -mword-relocations \
			-ffunction-sections \
			$(ARCH)

CFLAGS	+=	$(INCLUDE) -D__3DS__ $(EXTRA_DEFS)
CFLAGS	+=	-ffile-prefix-map=$(TOPDIR)=. -ffile-prefix-map=$(TOPDIR)/$(BUILD)=build

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS	:= -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -ljansson -lcitro2d -lcitro3d -lctru -lm

LIBDIRS	:= $(PORTLIBS) $(CTRULIB)

ifneq ($(BUILD),$(notdir $(CURDIR)))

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
SHLISTFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.shlist)))
GFXFILES	:=	$(foreach dir,$(GRAPHICS),$(notdir $(wildcard $(dir)/*.t3s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

ifeq ($(strip $(CPPFILES)),)
	export LD	:=	$(CC)
else
	export LD	:=	$(CXX)
endif

ifeq ($(GFXBUILD),$(BUILD))
export T3XFILES :=  $(GFXFILES:.t3s=.t3x)
else
export ROMFS_T3XFILES	:=	$(patsubst %.t3s, $(GFXBUILD)/%.t3x, $(GFXFILES))
export T3XHFILES		:=	$(patsubst %.t3s, $(BUILD)/%.h, $(GFXFILES))
endif

export OFILES_SOURCES 	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES)) \
			$(PICAFILES:.v.pica=.shbin.o) $(SHLISTFILES:.shlist=.shbin.o) \
			$(addsuffix .o,$(T3XFILES))

export OFILES := $(OFILES_BIN) $(OFILES_SOURCES)

export HFILES	:=	$(PICAFILES:.v.pica=_shbin.h) $(SHLISTFILES:.shlist=_shbin.h) \
			$(addsuffix .h,$(subst .,_,$(BINFILES))) \
			$(GFXFILES:.t3s=.h)

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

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
	export APP_ICON := $(TOPDIR)/$(ICON)
endif

ifeq ($(strip $(NO_SMDH)),)
	export _3DSXFLAGS += --smdh=$(CURDIR)/$(TARGET).smdh
endif

ifneq ($(ROMFS),)
	export _3DSXFLAGS += --romfs=$(CURDIR)/$(ROMFS)
endif


.DEFAULT_GOAL := all
UI_FONTS := body14 body16 body18 title20 title22 title24
FONTS := $(foreach f,$(UI_FONTS),romfs/fonts/$(f).bcfnt) romfs/fonts/inter.bcfnt romfs/fonts/bebas.bcfnt romfs/fonts/mono.bcfnt
FONT_DEPS := tools/font_metrics.py tools/glyphs.txt $(wildcard romfs/i18n/*.txt) assets/fonts/noto-sans-jp-regular.otf

romfs/fonts/body%.bcfnt: $(FONT_DEPS) assets/fonts/inter-semibold.ttf
	@mkdir -p romfs/fonts
	python3 tools/font_metrics.py bcfnt body$* $@

romfs/fonts/title%.bcfnt: $(FONT_DEPS) assets/fonts/inter-bold.ttf
	@mkdir -p romfs/fonts
	python3 tools/font_metrics.py bcfnt title$* $@

romfs/fonts/inter.bcfnt: $(FONT_DEPS) assets/fonts/inter-variable.ttf
	@mkdir -p romfs/fonts
	python3 tools/font_metrics.py bcfnt legacy $@

romfs/fonts/bebas.bcfnt: $(FONT_DEPS) assets/fonts/bebas-neue-v16-latin-400.ttf
	@mkdir -p romfs/fonts
	python3 tools/font_metrics.py bcfnt brand $@

romfs/fonts/mono.bcfnt: assets/fonts/jetbrains-mono-regular.ttf tools/glyphs_mono.txt
	@mkdir -p romfs/fonts
	mkbcfnt -s 7.5 -w tools/glyphs_mono.txt -o $@ $<

MAKEROM    ?= $(firstword $(wildcard tools/bin/makerom) makerom)
BANNERTOOL ?= $(firstword $(wildcard tools/bin/bannertool) bannertool)
SMDH_REGIONS := regionfree
VER_MAJOR  := $(word 1,$(subst ., ,$(APP_VERSION)))
VER_PATCH  := $(word 3,$(subst ., ,$(APP_VERSION)))

cia: all
	$(BANNERTOOL) makebanner -i $(BANNER_PNG) -a $(BANNER_WAV) -o $(BUILD)/banner.bnr
	$(BANNERTOOL) makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i $(ICON) -r $(SMDH_REGIONS) -o $(BUILD)/icon.icn
	$(MAKEROM) -f cia -o $(TARGET).cia -target t -exefslogo -elf $(TARGET).elf -rsf $(RSF) \
		-icon $(BUILD)/icon.icn -banner $(BUILD)/banner.bnr -major $(VER_MAJOR) -micro $(VER_PATCH)
	@echo built $(TARGET).cia $(APP_VERSION)

.PHONY: all clean cia

all: $(FONTS) $(BUILD) $(GFXBUILD) $(DEPSDIR) $(ROMFS_T3XFILES) $(T3XHFILES)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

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

clean:
	@echo clean ...
	@rm -rf build-official build-dev $(TARGET).3dsx $(OUTPUT).smdh $(TARGET).elf $(TARGET).cia

$(GFXBUILD)/%.t3x	$(BUILD)/%.h	:	%.t3s
	@echo $(notdir $<)
	@tex3ds -i $< -H $(BUILD)/$*.h -d $(DEPSDIR)/$*.d -o $(GFXBUILD)/$*.t3x

else

$(OUTPUT).3dsx	:	$(OUTPUT).elf $(_3DSXDEPS)

$(OFILES_SOURCES) : $(HFILES)

$(OUTPUT).elf	:	$(OFILES)

quirc.o decode.o identify.o version_db.o : CFLAGS += -Wno-sign-compare -Wno-type-limits -Wno-unused-parameter

%.bin.o	%_bin.h :	%.bin
	@echo $(notdir $<)
	@$(bin2o)

.PRECIOUS	:	%.t3x %.shbin
%.t3x.o	%_t3x.h :	%.t3x
	$(SILENTMSG) $(notdir $<)
	$(bin2o)

%.shbin.o %_shbin.h : %.shbin
	$(SILENTMSG) $(notdir $<)
	$(bin2o)

-include $(DEPSDIR)/*.d

endif
