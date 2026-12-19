# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
RF := third_party/radiofoundry
DM := third_party/dm32/src
SDK := third_party/icap
INCLUDES := -Iinclude -I$(RF)/core -I$(RF)/hal -I$(DM) -I$(SDK)
FLAGS := -std=gnu11 -Os -Wall -Wextra -Werror -fno-strict-aliasing -ffunction-sections -fdata-sections
CPPFLAGS += $(INCLUDES) -DCONFIG_AIR_AES=0 -DCONFIG_P25_DES=0 -DCONFIG_P25=1 -DCONFIG_YSF=1 -DCONFIG_NXDN=1 -DCONFIG_P25_TRUNK=1 -DCONFIG_NXDN_SCRAMBLER=0
CODE := $(sort $(shell find $(RF)/core $(DM) src -name '*.c'))
OBJECTS := $(patsubst %.c,build/%.o,$(CODE))
.PHONY: all test clean arm
all: build/libdv.a
build/third_party/%.o: FLAGS += -Wno-unused-parameter
build/%.o: %.c
	@mkdir -p $(@D)
	@$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
build/libdv.a: $(OBJECTS)
	@$(AR) rcs $@ $^
clean:
	rm -rf build
-include $(OBJECTS:.o=.d)

ARMCC := arm-none-eabi-gcc
ARCH := -mcpu=cortex-a9 -marm -mfpu=neon-vfpv3 -mfloat-abi=hard
ARMFLAGS := $(ARCH) -ffreestanding -fno-builtin -fno-pic -fno-common -mword-relocations \
   -fno-section-anchors -fno-tree-loop-distribute-patterns -fno-unwind-tables -fno-asynchronous-unwind-tables
ARMOBJECTS := $(patsubst %.c,build/arm/%.o,$(CODE))
build/arm/third_party/%.o: FLAGS += -Wno-unused-parameter
build/arm/%.o: %.c
	@mkdir -p $(@D)
	@$(ARMCC) $(CPPFLAGS) $(FLAGS) $(ARMFLAGS) -MMD -MP -c $< -o $@
build/arm/libdv.a: $(ARMOBJECTS)
	arm-none-eabi-ar rcs $@ $^
-include $(ARMOBJECTS:.o=.d)

build/loop: tests/loop.c tests/p2_selftest_wave.inc build/libdv.a
	$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) $< build/libdv.a $(LDFLAGS) -o $@
test: vectors build/loop build/app-test
	./build/loop
	./build/app-test

APPS := build/DV705.APP build/DVBENCH.APP build/DVFILE.APP build/DVTX.APP
arm: $(APPS)
build/DV705.elf build/DVBENCH.elf build/DVFILE.elf build/DVTX.elf: build/%.elf: $(SDK)/icap_start.S app/main.c app/render.inc app/p2_file.inc app/ptt.inc app/memory.c build/arm/libdv.a $(SDK)/app.ld
	$(ARMCC) $(CPPFLAGS) $(FLAGS) $(ARMFLAGS) $(if $(findstring BENCH,$@),-DRAM_BENCH,) $(if $(findstring DVFILE,$@),-DFILE_TX,) $(if $(findstring DVTX,$@),-DRADIO_TX,) -nostdlib -T $(SDK)/app.ld -Wl,--gc-sections,--emit-relocs,--no-dynamic-linker,-Map=$@.map $(filter-out %.ld %.inc,$^) -lgcc -o $@
	arm-none-eabi-size $@
build/%.APP: build/%.elf $(SDK)/mkapp.py
	python3 $(SDK)/mkapp.py $< $@ --name $* --models 1 --abi 3 --stack 12288 $(if $(findstring DVTX,$@),--mode DVTX:keep,)

.PHONY: emulate
emulate: arm vectors
	python3 tools/check_app.py $(APPS)
	arm-linux-gnueabihf-gcc -std=gnu11 -O2 -marm -mcpu=cortex-a9 -mfpu=neon-vfpv3 -static -Wall -Wextra -Werror -I$(SDK) tests/icap_arm.c -o build/icap-test
	qemu-arm -cpu cortex-a9 build/icap-test

build/app-test: app/main.c app/render.inc app/p2_file.inc app/ptt.inc tests/icap_arm.c tests/ptt_mock.inc tests/p2_selftest_wave.inc build/libdv.a
	@$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) -Dapp_main=bench_main -DRAM_BENCH -c app/main.c -o build/bench.o
	@$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) -Dapp_main=monitor_main -c app/main.c -o build/monitor.o
	@$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) -Dapp_main=file_main -DFILE_TX -c app/main.c -o build/file.o
	@$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) -Dapp_main=ptt_main -DRADIO_TX -c app/main.c -o build/ptt.o
	@$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) -DNATIVE_TEST tests/icap_arm.c build/ptt.o build/bench.o build/monitor.o build/file.o build/libdv.a $(LDFLAGS) -o $@

build/vectors: tests/vectors.c tests/p2_selftest_wave.inc build/libdv.a
	$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) $< build/libdv.a $(LDFLAGS) -o $@
.PHONY: vectors
vectors: build/vectors
	./build/vectors

build/p2-relay: tests/p2_relay.c build/libdv.a
	$(CC) $(CPPFLAGS) $(FLAGS) $(CFLAGS) $< build/libdv.a $(LDFLAGS) -o $@
