# Mega Man X4 for the Wii. First: sh translate.sh DISC.bin, one folder up. Then, from that folder:
#   make -C wii                                       builds build-wii/boot.dol
#   make -C wii install STICK=/Volumes/WII DISC="Mega Man X4 (USA).bin"      and puts it on the SD card or USB stick
# Needs devkitPPC, libogc and libfat ("wii-dev" in devkitPro's pacman). See ../BUILDING.md
ifeq ($(strip $(DEVKITPPC)),)
$(error DEVKITPPC is not set: install devkitPro's wii-dev and open a new terminal)
endif
ROOT    := $(abspath ..)
OUT     := $(ROOT)/build-wii
CXX     := $(DEVKITPPC)/bin/powerpc-eabi-g++
ELF2DOL := $(DEVKITPRO)/tools/bin/elf2dol
FLAGS   := -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -g -w -fsigned-char -fno-math-errno -fno-trapping-math -fno-stack-protector \
           -DNDEBUG -ffunction-sections -fdata-sections -flto=auto -fuse-linker-plugin
INC     := -I$(ROOT)/runtime -I$(ROOT)/wii/astro -I$(DEVKITPRO)/libogc/include
GEN     := $(wildcard $(ROOT)/gen/*.cpp)
SRC     := $(GEN) $(wildcard $(ROOT)/machine/*.cpp) $(ROOT)/wii/main_x4.cpp $(ROOT)/wii/gx_psx.cpp $(ROOT)/wii/astro/mem2.cpp
ifeq ($(GEN)$(filter clean,$(MAKECMDGOALS)),)
$(error No translated code: run  sh translate.sh "your disc.bin"  first)
endif
OBJS    := $(SRC:$(ROOT)/%.cpp=$(OUT)/%.o)
OPT     := -O3

all: $(OUT)/boot.dol
$(OUT)/gen/%.o: OPT := -Os
$(OUT)/%.o: $(ROOT)/%.cpp
	@mkdir -p $(dir $@) && echo CXX $(notdir $<) && $(CXX) -std=gnu++20 $(OPT) $(FLAGS) $(INC) -MMD -c $< -o $@
$(OUT)/boot.dol: $(OBJS)
	@echo LINK && $(CXX) $(FLAGS) -O3 -Wl,--gc-sections -L$(DEVKITPRO)/libogc/lib/wii $(OBJS) -lfat -lwiiuse -lbte -logc -lm -o $(OUT)/x4.elf
	@$(ELF2DOL) $(OUT)/x4.elf $@ && ls -l $@
install: all
	@test -d "$(STICK)" || { echo 'Say where the card or stick is: STICK=/Volumes/WII'; exit 1; }
	mkdir -p "$(STICK)/cps2/games" "$(STICK)/cps2/mmx4"
	cp $(OUT)/boot.dol "$(STICK)/cps2/games/mmx4.dol"
	@test -z "$(DISC)" || { echo "Copying the disc (565 MB)..."; cp "$(DISC)" "$(STICK)/cps2/mmx4/mmx4.bin"; }
clean:
	rm -rf $(OUT)
.PHONY: all install clean
-include $(OBJS:.o=.d)
