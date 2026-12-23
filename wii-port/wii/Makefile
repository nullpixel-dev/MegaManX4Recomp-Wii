# Mega Man X4 and X5 for the Wii. First: sh translate.sh mmx4 DISC.bin, one folder up. Then, from that folder:
#   make -C wii GAME=mmx4                             builds build-mmx4/boot.dol
#   make -C wii GAME=mmx4 install STICK=/Volumes/WII DISC="Mega Man X4 (USA).bin"      and puts it on the SD card or USB stick
# (or mmx5)
# Needs devkitPPC, libogc and libfat ("wii-dev" in devkitPro's pacman). See ../BUILDING.md
ifeq ($(strip $(DEVKITPPC)),)
$(error DEVKITPPC is not set: install devkitPro's wii-dev and open a new terminal)
endif
GAME    ?= mmx4
ifeq ($(filter mmx4 mmx5,$(GAME)),)
$(error GAME is mmx4 or mmx5)
endif
ROOT    := $(abspath ..)
OUT     := $(ROOT)/build-$(GAME)
CXX     := $(DEVKITPPC)/bin/powerpc-eabi-g++
ELF2DOL := $(DEVKITPRO)/tools/bin/elf2dol
FLAGS   := -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -g -w -fsigned-char -fno-math-errno -fno-trapping-math -fno-stack-protector \
           -DNDEBUG -ffunction-sections -fdata-sections -flto=auto -fuse-linker-plugin
INC     := $(if $(filter mmx5,$(GAME)),-DPSX_MMX5) -I$(ROOT)/runtime -I$(ROOT)/wii/astro -I$(DEVKITPRO)/libogc/include
GEN     := $(wildcard $(ROOT)/gen/$(GAME)/*.cpp)
SRC     := $(GEN) $(wildcard $(ROOT)/machine/*.cpp) $(ROOT)/wii/main_psx.cpp $(ROOT)/wii/gx_psx.cpp $(ROOT)/wii/astro/mem2.cpp
ifeq ($(GEN)$(filter clean,$(MAKECMDGOALS)),)
$(error No translated code: run  sh translate.sh $(GAME) "your disc.bin"  first)
endif
OBJS    := $(SRC:$(ROOT)/%.cpp=$(OUT)/%.o)
OPT     := -O3

all: $(OUT)/boot.dol
$(OUT)/gen/$(GAME)/%.o: OPT := -Os
$(OUT)/%.o: $(ROOT)/%.cpp
	@mkdir -p $(dir $@) && echo CXX $(notdir $<) && $(CXX) -std=gnu++20 $(OPT) $(FLAGS) $(INC) -MMD -c $< -o $@
$(OUT)/boot.dol: $(OBJS)
	@echo LINK && $(CXX) $(FLAGS) -O3 -Wl,--gc-sections -L$(DEVKITPRO)/libogc/lib/wii $(OBJS) -lfat -lwiiuse -lbte -logc -lm -o $(OUT)/game.elf
	@$(ELF2DOL) $(OUT)/game.elf $@ && ls -l $@
install: all
	@test -d "$(STICK)" || { echo 'Say where the card or stick is: STICK=/Volumes/WII'; exit 1; }
	mkdir -p "$(STICK)/cps2/games" "$(STICK)/cps2/$(GAME)"
	cp $(OUT)/boot.dol "$(STICK)/cps2/games/$(GAME).dol"
	@test -z "$(DISC)" || { echo "Copying the disc (about 560 MB)..."; cp "$(DISC)" "$(STICK)/cps2/$(GAME)/$(GAME).bin"; }
clean:
	rm -rf $(OUT)
.PHONY: all install clean
-include $(OBJS:.o=.d)
