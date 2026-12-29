#---------------------------------------------------------------------------------
# Makefile — That's Not My Neighbor 3DS (motor C + libctru + citro2d)
#
# Requiere devkitPro (devkitARM + libctru + citro2d) y, para los recursos,
# haber generado antes romfs/ con:
#     python tools/build_romfs.py
#
# Uso (desde la carpeta del proyecto, con DEVKITPRO/DEVKITARM definidos):
#     make            -> TNMN3DS.3dsx (con romfs incrustada) + TNMN3DS.smdh
#     make clean
#---------------------------------------------------------------------------------
.SUFFIXES:

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

#---------------------------------------------------------------------------------
# Configuracion del proyecto
#---------------------------------------------------------------------------------
TARGET       := TNMN3DS
BUILD        := build
SOURCES      := source
DATA         :=
INCLUDES     := include
ROMFS        := romfs

APP_TITLE    := That's Not My Neighbor 3DS
APP_DESCRIPTION := Port de That's Not My Neighbor a Nintendo 3DS
APP_AUTHOR   := leodelasaguas

#---------------------------------------------------------------------------------
# Opciones de compilacion
#---------------------------------------------------------------------------------
ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS   := -g -Wall -Wextra -O2 -mword-relocations \
            -ffunction-sections $(ARCH)

# Rutas completas (no dependemos de variables exportadas al submake):
# TOPDIR es el proyecto y en el submake CURDIR es build/.
CFLAGS   += -I$(TOPDIR)/include -I$(DEVKITPRO)/libctru/include \
            -I$(TOPDIR)/$(BUILD) -D__3DS__

ASFLAGS  := -g $(ARCH)

LDFLAGS  = -specs=3dsx.specs -g $(ARCH) -L$(DEVKITPRO)/libctru/lib \
           -Wl,-Map,$(notdir $*.map)

LIBS     := -lcitro2d -lcitro3d -lctru -lm

LIBDIRS  := $(CTRULIB)

#---------------------------------------------------------------------------------
# A partir de aqui no hace falta editar (salvo anadir formatos de datos)
#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT    := $(CURDIR)/$(TARGET)
export TOPDIR    := $(CURDIR)
export VPATH     := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
                    $(foreach dir,$(DATA),$(CURDIR)/$(dir))
export DEPSDIR   := $(CURDIR)/$(BUILD)

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))

# Proyecto en C puro: se enlaza con el compilador de C
ifeq ($(strip $(CPPFILES)),)
	export LD := $(CC)
else
	export LD := $(CXX)
endif

export OFILES_SOURCES := $(CFILES:.c=.o)
export OFILES    := $(OFILES_SOURCES)
export HFILES    := $(wildcard $(CURDIR)/include/*.h)

export INCLUDE   := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                    $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                    -I$(CURDIR)/$(BUILD)
export LIBPATHS  := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

export _3DSXDEPS := $(if $(NO_SMDH),,$(OUTPUT).smdh)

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

.PHONY: all clean

#---------------------------------------------------------------------------------
all: $(BUILD)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

$(BUILD):
	@mkdir -p $@

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).3dsx $(OUTPUT).smdh $(TARGET).elf $(TARGET).cia

#---------------------------------------------------------------------------------
else

$(OUTPUT).3dsx : $(OUTPUT).elf $(_3DSXDEPS)

$(OFILES_SOURCES) : $(HFILES)

$(OUTPUT).elf : $(OFILES)

-include $(DEPSDIR)/*.d

#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------
