.SUFFIXES:

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

TARGET      := wotw_nx
BUILD       := build
SOURCES     := source source/engine source/softfloat source/runtime/assets source/runtime/platform source/runtime/snd source/runtime/gfx
DATA        :=
INCLUDES    := source source/softfloat

APP_TITLE   := Tom and Jerry War of the Whiskers
APP_AUTHOR  := JohnJames29
APP_VERSION := 1.0.0

ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
DEFINES := -D_GNU_SOURCE=1 -D__SWITCH__ -DTJ_SWITCH_TRANSLATED -DSOFTFLOAT_FAST_INT64 -DLITTLEENDIAN=1
DEFINES += -DTJ_SWITCH_CONTROLS=1
CFLAGS := -g -Wall -O3 -fomit-frame-pointer -ffunction-sections -fdata-sections $(ARCH) $(DEFINES)
CFLAGS += $(INCLUDE) -DINLINE_LEVEL=5 -DSOFTFLOAT_FAST_DIV32TO16 -DSOFTFLOAT_FAST_DIV64TO32
CXXFLAGS := -g -Wall -O3 -fomit-frame-pointer -ffunction-sections -fdata-sections $(ARCH) $(DEFINES) $(INCLUDE) -std=gnu++17 -fno-rtti -fno-exceptions
ASFLAGS := -g $(ARCH) -Wa,-I"$(TOPDIR)"
LDFLAGS = -specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,--gc-sections,-Map,$(notdir $*.map)
LIBS := -ldeko3d -lEGL -lGLESv2 -lglapi -ldrm_nouveau -lnx -lm
LIBDIRS := $(PORTLIBS) $(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT := $(CURDIR)/$(TARGET)
export TOPDIR := $(CURDIR)
export VPATH := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)
CPPFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
CFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
SFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
export LD := $(CXX)
export OFILES_SRC := $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES := $(OFILES_SRC)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
                  $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                  -I$(CURDIR)/$(BUILD)
export LIBPATHS := $(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export NROFLAGS += --nacp=$(CURDIR)/$(TARGET).nacp --icon=$(CURDIR)/assets/public_icon.jpg

.PHONY: $(BUILD) clean all
all: $(BUILD)

.PHONY: check-native
check-native:
	@if [ ! -f source/engine/native/generated_regions.inc ]; then printf "%s\n" "Run python3 tools/prepare_native.py --xbe /path/to/your/default.xbe first."; exit 1; fi
$(BUILD): check-native
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile
clean:
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf
else
DEPENDS := $(OFILES:.o=.d)
.PHONY: all
all: $(OUTPUT).nro
$(OUTPUT).nro: $(OUTPUT).elf $(OUTPUT).nacp
$(OUTPUT).elf: $(OFILES)
startup_crt_data.o: $(TOPDIR)/assets/startup/startup.bin
-include $(DEPENDS)
endif
