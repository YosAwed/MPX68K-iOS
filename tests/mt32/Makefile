CXX ?= c++
MT32 = ../../X68000 Shared/MT32
SAN ?= -fsanitize=address,undefined
MUNT = "$(MT32)"/mt32emu/*.cpp "$(MT32)/mt32emu/sha1/sha1.cpp"
SOURCES = "$(MT32)/MT32Bridge.cpp" $(MUNT)
.PHONY: all clean rom
# Munt shifts negative samples when it renders; that is not what test_parts checks.
all:
	$(CXX) -std=c++11 -O1 -g $(SAN) test_bridge.cpp $(SOURCES) -o /tmp/mpx68k-test-mt32
	/tmp/mpx68k-test-mt32
	$(CXX) -std=c++11 -O1 -g $(SAN) -fno-sanitize=shift test_parts.cpp $(MUNT) -o /tmp/mpx68k-test-mt32-parts
	/tmp/mpx68k-test-mt32-parts
clean:
	rm -f /tmp/mpx68k-test-mt32 /tmp/mpx68k-test-mt32-parts /tmp/mpx68k-test-mt32-rom

# Optional: make -C tests/mt32 rom ROM_DIR='/path/to/your/MT-32 ROM folder'
rom:
	$(CXX) -std=c++11 -O2 test_rom.cpp $(SOURCES) -o /tmp/mpx68k-test-mt32-rom
	/tmp/mpx68k-test-mt32-rom "$(ROM_DIR)"
