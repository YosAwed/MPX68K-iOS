// Checks X68MT32_GetParts without ROMs: Munt runs on a made-up control ROM whose tables are
// empty except for what is set below, and the sounds are written over MIDI (SysEx).
// Includes the bridge to reach its instance, since X68MT32_Load accepts genuine ROMs only.
#include "../../X68000 Shared/MT32/MT32Bridge.cpp"
#include <cstdio>
#include <cstdlib>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAILED: %s (line %d)\n", #cond, __LINE__); std::exit(1); } } while (0)

// Offsets in the control ROMs (Synth.cpp, ControlROMMaps).
struct Unit {
    const char *control, *pcm;
    size_t pcmSize;
    int timbreRMap, timbreRCount, rhythmSettings, reserve, pan, rhythmMax, patchMax, systemMax, timbreMax;
};
static const Unit units[] = {
    {"ctrl_mt32_1_07", "pcm_mt32", 524288, 0x3200, 30, 0x73FE, 0x57B1, 0x57CC, 0x523C, 0x5248, 0x5258, 0x51F4},
    {"ctrl_cm32l_1_02", "pcm_cm32l", 1048576, 0x8500, 64, 0x8580, 0x4F93, 0x4FAE, 0x48CB, 0x48CF, 0x48E8, 0x48FF},
};
enum { kFreeSpace = 0xA000 };

static const ROMInfo *romInfo(const char *shortName)
{
    for (const ROMInfo * const *info = ROMInfo::getFullROMInfos(); *info; ++info)
        if (!std::strcmp((*info)->shortName, shortName)) return *info;
    return nullptr;
}

static void send(std::vector<uint8_t> bytes) { CHECK(X68MT32_Send(bytes.data(), bytes.size())); }

static void sysex(uint32_t address, const std::vector<uint8_t> &data)
{
    std::vector<uint8_t> message = {0xF0, 0x41, 0x10, 0x16, 0x12,
                                    uint8_t(address >> 16), uint8_t(address >> 8), uint8_t(address)};
    message.insert(message.end(), data.begin(), data.end());
    unsigned sum = 0;
    for (size_t i = 5; i < message.size(); ++i) sum += message[i];
    message.push_back((128 - sum % 128) % 128);
    message.push_back(0xF7);
    send(message);
}

static void render(int blocks)
{
    float left[512], right[512];
    while (blocks-- > 0) CHECK(X68MT32_Render(left, right, 512));
}

static const X68MT32PartState *state()
{
    static X68MT32PartState parts[X68MT32_PART_COUNT];
    CHECK(X68MT32_GetParts(parts));
    return parts;
}

static bool has(const X68MT32PartState &part, int note) { return (part.keys[note / 64] >> (note % 64)) & 1; }
static int count(const X68MT32PartState &part)
{
    int notes = 0;
    for (int note = 0; note < 128; ++note) notes += has(part, note);
    return notes;
}

// A plain synthesised (no PCM) sound that sustains and is released quickly.
static std::vector<uint8_t> timbre(const char *name)
{
    std::vector<uint8_t> t(sizeof(TimbreParam), 0);
    TimbreParam *p = reinterpret_cast<TimbreParam *>(t.data());
    std::memcpy(p->common.name, name, 10);
    p->common.partialMute = 1;
    TimbreParam::PartialParam &partial = p->partial[0];
    partial.wg.pitchCoarse = 36;
    partial.wg.pitchFine = 50;
    partial.wg.pitchKeyfollow = 11;
    partial.tvf.cutoff = 100;
    partial.tva.level = 100;
    partial.tva.veloSensitivity = 50;
    for (Bit8u &level : partial.tva.envLevel) level = 100;
    return t;
}

static void check(const Unit &unit)
{
    std::vector<Bit8u> control(65536, 0), pcm(unit.pcmSize, 0);
    // Parameter limits: allow everything.
    for (int i = 0; i < 4; ++i) control[unit.rhythmMax + i] = 0x7F;
    for (int i = 0; i < 16; ++i) control[unit.patchMax + i] = 0x7F;
    for (int i = 0; i < 23; ++i) control[unit.systemMax + i] = 0x7F;
    for (size_t i = 0; i < sizeof(TimbreParam::CommonParam) + sizeof(TimbreParam::PartialParam); ++i)
        control[unit.timbreMax + i] = 0x7F;
    for (int i = 0; i < 9; ++i) {
        control[unit.reserve + i] = i < 8 ? 3 : 8;
        control[unit.pan + i] = 7;
    }
    // The rhythm timbres all sound the same; notes 42 and 46 are the hi-hats, 36 another drum.
    const std::vector<uint8_t> drum = timbre("TestDrum  ");
    std::memcpy(&control[kFreeSpace], drum.data(), drum.size());
    for (int i = 0; i < unit.timbreRCount; ++i) {
        control[unit.timbreRMap + i * 2] = kFreeSpace & 0xFF;
        control[unit.timbreRMap + i * 2 + 1] = kFreeSpace >> 8;
    }
    for (int i = 0; i < 85; ++i) {
        Bit8u *key = &control[unit.rhythmSettings + i * 4];
        key[0] = 127; // off
        key[1] = 100;
        key[2] = 7;
    }
    control[unit.rhythmSettings + (36 - 24) * 4] = 64;
    control[unit.rhythmSettings + (42 - 24) * 4] = 64 + 6;
    control[unit.rhythmSettings + (46 - 24) * 4] = 64 + 7;

    const ROMInfo *controlInfo = romInfo(unit.control), *pcmInfo = romInfo(unit.pcm);
    CHECK(controlInfo && pcmInfo);
    // The images pass for the genuine ones by the digests given here.
    ArrayFile controlFile(control.data(), control.size(), controlInfo->sha1Digest);
    ArrayFile pcmFile(pcm.data(), pcm.size(), pcmInfo->sha1Digest);
    instance.controlImage = ROMImage::makeROMImage(&controlFile, ROMInfo::getFullROMInfos());
    instance.pcmImage = ROMImage::makeROMImage(&pcmFile, ROMInfo::getFullROMInfos());
    CHECK(instance.openSynth());

    // Silent after opening.
    for (int i = 0; i < X68MT32_PART_COUNT; ++i) {
        const X68MT32PartState &part = state()[i];
        CHECK(count(part) == 0 && part.velocity == 0 && !part.isHeld && part.noteOns == 0);
        CHECK(part.outputLevel == 80 && part.panpot == 7);
    }

    // A chord on part 1 (MIDI channel 2): every key, the loudest velocity, the timbre's name.
    sysex(0x040000, timbre("TestSynth "));
    send({0x91, 60, 70, 64, 100, 67, 80});
    render(4);
    CHECK(count(state()[0]) == 3 && has(state()[0], 60) && has(state()[0], 64) && has(state()[0], 67));
    CHECK(state()[0].velocity == 100 && state()[0].isHeld && state()[0].noteOns == 3);
    CHECK(!std::strcmp(state()[0].timbreName, "TestSynth "));
    for (int i = 1; i < X68MT32_PART_COUNT; ++i) CHECK(count(state()[i]) == 0 && state()[i].noteOns == 0);

    // Released keys go away (note off, and note on with velocity 0, which is not a new note).
    send({0x81, 64, 0});
    render(100);
    CHECK(count(state()[0]) == 2 && !has(state()[0], 64) && state()[0].velocity == 80);
    send({0x91, 60, 0, 67, 0});
    render(100);
    CHECK(count(state()[0]) == 0 && state()[0].velocity == 0 && !state()[0].isHeld && state()[0].noteOns == 3);

    // A key struck again before the next look is still seen as a new note.
    send({0x91, 60, 90});
    render(1);
    send({0x81, 60, 0, 0x91, 60, 90});
    render(4);
    CHECK(count(state()[0]) == 1 && state()[0].noteOns == 5);

    // Notes are reported as they sound, with the part's key shift (here an octave up).
    send({0x81, 60, 0});
    render(100);
    sysex(0x030002, {36});
    sysex(0x040000, timbre("TestSynth ")); // the write above resets the part's timbre
    send({0x91, 60, 90});
    render(4);
    CHECK(count(state()[0]) == 1 && has(state()[0], 72));

    // Volume and pan (MIDI pan 0 is right on this module's scale, as Munt stores it).
    send({0xB1, 7, 127, 10, 127});
    render(1);
    CHECK(state()[0].outputLevel == 100 && state()[0].panpot == 14);
    send({0xB1, 10, 0});
    render(1);
    CHECK(state()[0].panpot == 0);

    // The rhythm part (MIDI channel 10): hi-hats are reported by their notes, not Munt's keys 0 / 1.
    send({0x99, 36, 100, 42, 110});
    render(2);
    const X68MT32PartState &rhythm = state()[8];
    CHECK(count(rhythm) == 2 && has(rhythm, 36) && has(rhythm, 42) && rhythm.noteOns == 2);
    CHECK(!std::strcmp(rhythm.timbreName, "TestDrum  "));
    send({0x99, 46, 110});
    render(2);
    CHECK(has(state()[8], 46) && !has(state()[8], 0) && !has(state()[8], 1));

    // With a second closed hi-hat assigned (note 44), the one that was struck is reported.
    sysex(0x030110 + (44 - 24) * 4, {64 + 6});
    send({0x99, 44, 110});
    render(2);
    CHECK(has(state()[8], 44) && !has(state()[8], 42));
    send({0x99, 42, 110});
    render(2);
    CHECK(has(state()[8], 42) && !has(state()[8], 44));

    // Part 2 on MIDI channel 1, then switched off, then on part 1's channel: only the notes
    // it is given count, not what the channel has played before.
    sysex(0x10000E, {0});
    send({0x90, 72, 100});
    render(2);
    CHECK(state()[1].noteOns == 1);
    sysex(0x10000E, {16});
    send({0x90, 72, 100});
    render(2);
    CHECK(state()[1].noteOns == 1);
    sysex(0x10000E, {1});
    render(2);
    CHECK(state()[1].noteOns == 1);
    send({0x91, 62, 100});
    render(2);
    CHECK(state()[1].noteOns == 2);

    // Reset starts over; unloading ends it.
    CHECK(X68MT32_Reset());
    CHECK(count(state()[0]) == 0 && state()[0].noteOns == 0 && state()[0].outputLevel == 80);
    instance.closeSynth();
    CHECK(!X68MT32_GetParts(nullptr));
    ROMImage::freeROMImage(instance.controlImage);
    ROMImage::freeROMImage(instance.pcmImage);
    instance.controlImage = instance.pcmImage = nullptr;
    std::printf("MT-32 part state checks passed for %s (no ROMs)\n", unit.control);
}

int main()
{
    for (const Unit &unit : units) check(unit);
    return 0;
}
