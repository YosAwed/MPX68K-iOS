// Checks X68Native_GetParts without ROMs: the engine runs on made-up ROMs that hold only
// what is set below. Includes the engine to look at its parts and voices directly.
#include "../../X68000 Shared/SC55Native/Native.cpp"
#include <cstdio>
#include <cstdlib>
#include <string>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAILED: %s (line %d)\n", #cond, __LINE__); std::exit(1); } } while (0)

using Bytes = std::vector<uint8_t>;

static void put16(Bytes &rom, size_t at, unsigned value) {
    rom[at] = uint8_t(value >> 8);
    rom[at + 1] = uint8_t(value);
}

static Bytes cpuROM() {
    // The least that passes for the v1.21 layout, plus tables for a sound that lasts.
    Bytes rom(0x8000);
    rom[0x7412 + 64] = 127;
    for (unsigned i = 0; i <= 20; ++i) put16(rom, 0x14c6 + 2 * i, i * 0x7fff / 10);
    for (unsigned i = 0; i < 256; ++i) rom[0x6b8f + i] = 255;
    for (unsigned i = 0; i < 129; ++i) rom[0x6c8f + i] = 127;
    for (unsigned i = 0; i < 257; ++i) put16(rom, 0x6d10 + 2 * i, i * 255);
    for (unsigned i = 0; i < 128; ++i) put16(rom, 0x6f12 + 2 * i, 1 + i);
    return rom;
}

static Bytes controlROM() {
    Bytes rom(0x40000);
    std::fill(rom.begin() + 0x30000, rom.begin() + 0x38080, uint8_t(0xff));
    // Instrument 0 with one partial, played by tone 0 and sample 0 on every key.
    put16(rom, 0x30000, 0);
    std::memcpy(&rom[0x10000], "TestTone 1  ", 12);
    rom[0x10000 + 18] = 1;
    uint8_t *layer = &rom[0x10000 + 32];
    layer[10] = 64;          // No transposition
    layer[13] = 64 + 10;     // Key follow
    layer[67] = layer[68] = 127; // Every velocity
    for (int i = 0; i < 16; ++i) rom[0x1bd00 + 12 + i] = 127;
    uint8_t *sample = &rom[0x1dec0];
    put16(rom, 0x1dec0 + 6, 1000); // Length
    put16(rom, 0x1dec0 + 8, 1000); // All of it loops
    sample[0] = 127;
    sample[11] = 60;
    put16(rom, 0x1dec0 + 12, 1024);
    put16(rom, 0x1dec0 + 14, 1024);
    // One drum set. Note 36 plays the instrument and ignores note offs, 38 takes them.
    rom[0x38000] = 0;
    uint8_t *kit = &rom[0x38080];
    std::memcpy(kit + 1152, "TESTDRUMS   ", 12);
    for (unsigned note = 0; note < 128; ++note) {
        kit[256 + note] = 127;
        kit[384 + note] = 60;
        kit[640 + note] = 64;
        kit[1024 + note] = note == 38 ? 17 : 16;
    }
    // Power-on: volume 100 and pan 64 on every part.
    for (unsigned part = 0; part < 16; ++part) {
        rom[0x3ca00 + 0x48 + 112 * part + 8] = 100;
        rom[0x3ca00 + 0x48 + 112 * part + 9] = 64;
    }
    for (unsigned curve = 0; curve < 10; ++curve)
        for (unsigned i = 0; i < 128; ++i) rom[0x3d1e8 + curve * 128 + i] = uint8_t(i);
    return rom;
}

static void send(const Bytes &bytes) { CHECK(X68Native_Send(bytes.data(), bytes.size())); }
static void gs(uint8_t page, uint8_t offset, uint8_t value) {
    const unsigned sum = 0x40 + page + offset + value;
    send({0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, page, offset, value, uint8_t((128 - (sum & 127)) & 127), 0xf7});
}
static void render() {
    float left[1024], right[1024];
    CHECK(X68Native_Render(left, right, 1024));
}

static const X68NativePartState &part(unsigned number) { // From 1
    static X68NativePartState parts[X68NATIVE_PART_COUNT];
    CHECK(X68Native_GetParts(parts));
    return parts[number - 1];
}
static bool has(const uint64_t *keys, int note) { return (keys[note / 64] >> (note % 64)) & 1; }
static int count(const uint64_t *keys) {
    int notes = 0;
    for (int note = 0; note < 128; ++note) notes += has(keys, note);
    return notes;
}

int main() {
    CHECK(!X68Native_GetParts(nullptr));
    const Bytes cpu = cpuROM(), control = controlROM(), wave(0x100000, 0x11);
    CHECK(X68Native_Load(cpu.data(), cpu.size(), control.data(), control.size(),
                         wave.data(), wave.data(), wave.data(), wave.size()));
    CHECK(X68Native_GetParts(nullptr));
    // Load plays a note to try the ROMs; it must not show.
    for (unsigned i = 1; i <= 16; ++i) {
        CHECK(!count(part(i).keys) && !count(part(i).heldKeys) && !part(i).noteOns && !part(i).level);
        CHECK(part(i).pan == 64 && part(i).isRhythm == (i == 10));
        CHECK(std::string(part(i).instrumentName) == (i == 10 ? "TESTDRUMS   " : "TestTone 1  "));
    }

    // A chord on part 2 only, in both words of the key set.
    send({0x91, 48, 100, 64, 100, 67, 100});
    render();
    CHECK(count(part(2).keys) == 3 && has(part(2).keys, 48) && has(part(2).keys, 64) && has(part(2).keys, 67));
    CHECK(count(part(2).heldKeys) == 3 && part(2).noteOns == 3);
    CHECK(!count(part(1).keys) && !part(1).noteOns);

    // A note off is not a new note, and a released key is never one that is held.
    send({0x81, 64, 0});
    render();
    CHECK(!has(part(2).heldKeys, 64) && count(part(2).heldKeys) == 2 && part(2).noteOns == 3);
    // The pedal holds a key.
    send({0xb1, 64, 127, 0x81, 48, 0});
    render();
    CHECK(has(part(2).heldKeys, 48));
    send({0xb1, 64, 0});
    render();
    CHECK(!has(part(2).heldKeys, 48) && has(part(2).heldKeys, 67));
    // A key struck twice between two looks counts twice.
    send({0x91, 72, 100, 72, 0, 72, 100});
    render();
    CHECK(has(part(2).keys, 72) && part(2).noteOns == 5);
    send({0xb1, 120, 0});
    render();
    CHECK(!count(part(2).keys) && !count(part(2).heldKeys));

    // Key shifts of the part and of the unit, which only new notes receive.
    gs(0x13, 0x16, 64 + 12);
    send({0x92, 60, 100});
    render();
    CHECK(count(part(3).keys) == 1 && has(part(3).keys, 72));
    gs(0x00, 0x05, 64 - 2);
    render();
    CHECK(has(part(3).keys, 72));
    send({0x92, 64, 100});
    render();
    CHECK(count(part(3).keys) == 2 && has(part(3).keys, 72) && has(part(3).keys, 74));

    // Drums show the notes received. Most ignore note offs.
    gs(0x10, 0x16, 64 + 12);
    send({0x99, 36, 100, 38, 100, 0x89, 36, 0, 38, 0});
    render();
    CHECK(part(10).noteOns == 2 && has(part(10).keys, 36) && has(part(10).heldKeys, 36));
    CHECK(!has(part(10).heldKeys, 38) && !has(part(10).keys, 48));

    // Pan, where 0 is the random position. CC10 cannot select it.
    send({0xb3, 10, 0, 0xb4, 10, 127});
    synth->channels[5].state.pan = 0;
    render();
    CHECK(part(4).pan == 1 && part(5).pan == 127 && part(6).pan == 0);
    // An undefined instrument has a blank name.
    send({0xc3, 5});
    render();
    CHECK(std::string(part(4).instrumentName) == std::string(12, ' '));

    // The level is that of the panel's bar.
    synth->partPeak[6] = 1;
    synth->partBar[6] = 0;
    render();
    X68NativePanelState panel{};
    CHECK(X68Native_GetPanelState(&panel) && part(7).level == panel.partLevels[6] && part(7).level == 16);

    // A GS reset ends the notes but keeps the counts, power-on clears them.
    const auto before = part(3).noteOns;
    CHECK(before == 2);
    gs(0x00, 0x7f, 0);
    render();
    CHECK(!count(part(3).keys) && part(3).noteOns == before);
    X68Native_Reset();
    CHECK(!part(3).noteOns && !part(7).level);
    X68Native_Unload();
    CHECK(!X68Native_GetParts(nullptr));
    std::printf("SC-55 part state checks passed (no ROMs)\n");
}
