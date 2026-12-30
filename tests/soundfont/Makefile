CXX ?= c++
SF = ../../X68000 Shared/SoundFont
SAN ?= -fsanitize=address,undefined
.PHONY: all clean font
all:
	python3 make_test_sf2.py /tmp/mpx68k-test.sf2
	$(CXX) -std=c++14 -O1 -g -Wall -Wextra $(SAN) test_engine.cpp "$(SF)/SoundFontEngine.cpp" -o /tmp/mpx68k-test-soundfont
	/tmp/mpx68k-test-soundfont /tmp/mpx68k-test.sf2
clean:
	rm -f /tmp/mpx68k-test.sf2 /tmp/mpx68k-test.sf2.wide /tmp/mpx68k-test-soundfont /tmp/mpx68k-test-soundfont-font

# Optional: make -C tests/soundfont font SF2='/path/to/MuseScore_General.sf2'
font:
	$(CXX) -std=c++14 -O2 test_font.cpp "$(SF)/SoundFontEngine.cpp" -o /tmp/mpx68k-test-soundfont-font
	/tmp/mpx68k-test-soundfont-font "$(SF2)" $(WAV)
