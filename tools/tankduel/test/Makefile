# Headless build of the MPX68K core plus harness.c (see README.md in ..).
PX68K := ../../../X68000 Shared/px68k
BUILD := build
CC ?= cc
CXX ?= c++
INC := -Ishim -I"$(PX68K)/x68k" -I"$(PX68K)/x11" -I"$(PX68K)/win32api" \
       -I"$(PX68K)/m68000" -I"$(PX68K)/m68000/c68k" -I"$(PX68K)/fmgen" -I"$(PX68K)"
DEFS := -O2 -w -DC68K_NO_JUMP_TABLE -DHAVE_C68K -D_GNU_SOURCE -include shim/pre.h

C_SRCS := $(addprefix x68k/,adpcm bg crtc crtc_timing d68k disk_d88 disk_dim disk_xdf dmac fdc fdd \
            gvram ioc irqh mem_wrap mfp midi palette pia ppi rtc sasi scc scsi sram sysport tvram) \
          $(addprefix x11/,CGROM_DAT IPLROM_DAT dswin joystick keyboard mouse prop scrbuf status timer windraw) \
          $(addprefix win32api/,dosio fake peace) m68000/common m68000/m68000 m68000/c68k/c68k m68000/c68k/c68kexec
CXX_SRCS := x11/winx68k fmgen/fmg_wrap fmgen/fmgen fmgen/fmtimer fmgen/opm
OBJS := $(addprefix $(BUILD)/,$(addsuffix .o,$(subst /,_,$(C_SRCS) $(CXX_SRCS))))

harness: $(OBJS) $(BUILD)/harness.o
	$(CXX) -o $@ $^ -lpthread -lm

$(BUILD)/harness.o: harness.c | $(BUILD)
	$(CC) -O2 -w -c -o $@ $<

define c_rule
$(BUILD)/$(subst /,_,$(1)).o: | $(BUILD)
	$(CC) $(DEFS) $(INC) -c -o $$@ "$(PX68K)/$(1).c"
endef
define cxx_rule
$(BUILD)/$(subst /,_,$(1)).o: | $(BUILD)
	$(CXX) $(DEFS) -fpermissive $(INC) -c -o $$@ "$(PX68K)/$(1).cpp"
endef
$(foreach s,$(C_SRCS),$(eval $(call c_rule,$(s))))
$(foreach s,$(CXX_SRCS),$(eval $(call cxx_rule,$(s))))

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD) harness *.ppm *.log
.PHONY: clean
