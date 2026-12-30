// Headless host API for the embedded Munt mt32emu library (LGPL-2.1-or-later).
// This file is part of MPX68K; see ../../ATTRIBUTION.md.

#include "MT32Bridge.h"

#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <mutex>
#include <vector>

#include "mt32emu/File.h"
#include "mt32emu/MidiStreamParser.h"
#include "mt32emu/ROMInfo.h"
#include "mt32emu/Structures.h"
#include "mt32emu/Synth.h"

using namespace MT32Emu;

namespace {

class QuietReportHandler : public ReportHandler {
public:
    bool overflowed = false;
    void printDebug(const char *, va_list) override {}
    void showLCDMessage(const char *) override {}
    bool onMIDIQueueOverflow() override {
        overflowed = true;
        return false; // drop the event
    }
};

void copyString(char *dst, size_t capacity, const char *src) {
    if (dst == nullptr || capacity == 0) return;
    std::strncpy(dst, src != nullptr ? src : "", capacity - 1);
    dst[capacity - 1] = '\0';
}

const ROMInfo *identify(const uint8_t *data, size_t size) {
    if (data == nullptr || size == 0) return nullptr;
    ArrayFile file(data, size);
    // Only complete images: split (Mux/half) dumps would need pairing first.
    return ROMInfo::getROMInfo(&file, ROMInfo::getFullROMInfos());
}

// Keeps track of the note-ons, which the synth's state alone does not tell: a key struck
// again between two looks at it would be missed.
class NoteCountingParser : public DefaultMidiStreamParser {
public:
    Bit32u noteOns[16] = {};            // per MIDI channel
    Bit32u struck[16][128] = {};        // the channel's noteOns when the key was last struck
    Bit32u counted[16] = {};            // noteOns already added to the parts
    Bit32u partNoteOns[X68MT32_PART_COUNT] = {};
    explicit NoteCountingParser(Synth &synth) : DefaultMidiStreamParser(synth) {}

protected:
    void handleShortMessage(const Bit32u message) override {
        const bool hasVelocity = ((message >> 16) & 0x7F) != 0;
        if ((message & 0xF0) == 0x90 && hasVelocity) {
            const Bit32u channel = message & 0x0F;
            struck[channel][(message >> 8) & 0x7F] = ++noteOns[channel];
        }
        DefaultMidiStreamParser::handleShortMessage(message);
    }
};

const Bit8u kRhythmPart = 8;

// Munt plays the closed and open hi-hat (rhythm timbres 7 and 8) as keys 1 and 0, so that
// they cut each other off. Returns the MIDI note such a key is assigned to, the one struck
// last if there are several. `struck` belongs to the rhythm part's channel.
Bit8u rhythmNote(Synth &synth, const Bit32u *struck, Bit8u key) {
    if (key > 1) return key;
    const Bit8u timbre = key == 1 ? 64 + 6 : 64 + 7;
    MemParams::RhythmTemp setup[85] = {};
    synth.readMemory(MT32EMU_MEMADDR(0x030110), sizeof(setup), reinterpret_cast<Bit8u *>(setup));
    Bit8u note = key;
    for (Bit8u i = 24; i < 24 + 85; ++i) {
        if (setup[i - 24].timbre == timbre && (note == key || struck[i] > struck[note])) note = i;
    }
    return note;
}

// The first MT-32s (control ROM v1.x) add a part's key shift when they set the pitch, so
// Munt's keys lack it there; on later units they include it.
bool addsKeyShiftLate(const ROMImage &controlImage) {
    const char *name = controlImage.getROMInfo()->shortName;
    return std::strncmp(name, "ctrl_mt32_1_", 12) == 0 || std::strcmp(name, "ctrl_mt32_bluer") == 0;
}

void readParts(Synth &synth, NoteCountingParser &parser, bool lateKeyShift, X68MT32PartState *parts) {
    MemParams::PatchTemp patches[X68MT32_PART_COUNT] = {};
    synth.readMemory(MT32EMU_MEMADDR(0x030000), sizeof(patches), reinterpret_cast<Bit8u *>(patches));
    Bit8u channels[X68MT32_PART_COUNT] = {};
    synth.readMemory(MT32EMU_MEMADDR(0x100000) + SYSTEM_CHAN_ASSIGN_START_OFF, sizeof(channels), channels);
    const Bit32u held = synth.getPartStates();
    // A part whose channel is off (16) has no strike history.
    static const Bit32u kNeverStruck[128] = {};
    const Bit8u rhythmChannel = channels[kRhythmPart];
    const Bit32u *rhythmStruck = rhythmChannel < 16 ? parser.struck[rhythmChannel] : kNeverStruck;
    for (Bit8u i = 0; i < X68MT32_PART_COUNT; ++i) {
        X68MT32PartState &part = parts[i];
        Bit8u keys[DEFAULT_MAX_PARTIALS], velocities[DEFAULT_MAX_PARTIALS];
        const Bit32u count = synth.getPlayingNotes(i, keys, velocities);
        const int shift = lateKeyShift && i != kRhythmPart ? int(patches[i].patch.keyShift) - 24 : 0;
        for (Bit32u n = 0; n < count; ++n) {
            const int key = i == kRhythmPart ? rhythmNote(synth, rhythmStruck, keys[n]) : keys[n];
            const int note = std::min(127, std::max(0, key + shift));
            part.keys[note / 64] |= uint64_t(1) << (note % 64);
            part.velocity = std::max(part.velocity, velocities[n]);
        }
        part.isHeld = (held >> i) & 1;
        part.outputLevel = patches[i].outputLevel;
        part.panpot = patches[i].panpot;
        if (channels[i] < 16) parser.partNoteOns[i] += parser.noteOns[channels[i]] - parser.counted[channels[i]];
        part.noteOns = parser.partNoteOns[i];
        copyString(part.timbreName, sizeof(part.timbreName), synth.getPatchName(i));
    }
    std::copy(parser.noteOns, parser.noteOns + 16, parser.counted);
}

// The emulated LCD, MIDI MESSAGE LED and part states, published after each render for the UI thread.
struct PublishedState {
    std::mutex mutex;
    char text[21] = {};
    bool midiMessageLED = false;
    X68MT32PartState parts[X68MT32_PART_COUNT] = {};
    bool valid = false;

    void publish(Synth *synth, NoteCountingParser *parser, bool lateKeyShift) {
        char current[21] = {};
        bool led = false;
        X68MT32PartState currentParts[X68MT32_PART_COUNT] = {};
        if (synth != nullptr) {
            led = synth->getDisplayState(current);
            readParts(*synth, *parser, lateKeyShift, currentParts);
        }
        std::lock_guard<std::mutex> lock(mutex);
        std::memcpy(text, current, sizeof(text));
        text[sizeof(text) - 1] = '\0';
        midiMessageLED = led;
        std::memcpy(parts, currentParts, sizeof(parts));
        valid = synth != nullptr;
    }
};

PublishedState publishedState;

// Queue sized so that one render period can never overflow: the host enqueues at most
// 64 KiB of MIDI per render and every queued (non-realtime) message is at least 2 bytes.
const Bit32u kMIDIQueueSize = 65536;

struct Instance {
    std::vector<Bit8u> controlData;
    std::vector<Bit8u> pcmData;
    ArrayFile *controlFile = nullptr;
    ArrayFile *pcmFile = nullptr;
    const ROMImage *controlImage = nullptr;
    const ROMImage *pcmImage = nullptr;
    QuietReportHandler report;
    Synth *synth = nullptr;
    NoteCountingParser *parser = nullptr;
    bool lateKeyShift = false;
    Bit16s interleaved[MAX_SAMPLES_PER_RUN * 2];

    void closeSynth() {
        publishedState.publish(nullptr, nullptr, false);
        delete parser;
        parser = nullptr;
        if (synth != nullptr) {
            synth->close();
            delete synth;
            synth = nullptr;
        }
    }

    bool openSynth() {
        closeSynth();
        if (controlImage == nullptr || pcmImage == nullptr) return false;
        synth = new Synth(&report);
        synth->selectRendererType(RendererType_BIT16S);
        if (!synth->open(*controlImage, *pcmImage, AnalogOutputMode_ACCURATE)) {
            delete synth;
            synth = nullptr;
            return false;
        }
        synth->setMIDIEventQueueSize(kMIDIQueueSize);
        // The host already delivers each message when its last byte left the emulated
        // MIDI board at 31.25 kbaud; Munt's own cable-delay emulation would add it twice.
        synth->setMIDIDelayMode(MIDIDelayMode_IMMEDIATE);
        parser = new NoteCountingParser(*synth);
        report.overflowed = false;
        lateKeyShift = addsKeyShiftLate(*controlImage);
        publishedState.publish(synth, parser, lateKeyShift);
        return true;
    }

    void unload() {
        closeSynth();
        if (controlImage != nullptr) ROMImage::freeROMImage(controlImage);
        if (pcmImage != nullptr) ROMImage::freeROMImage(pcmImage);
        controlImage = pcmImage = nullptr;
        delete controlFile;
        delete pcmFile;
        controlFile = pcmFile = nullptr;
        controlData.clear();
        pcmData.clear();
    }
};

Instance instance;

} // namespace

extern "C" int X68MT32_IdentifyROM(const uint8_t *data, size_t size,
                                   char *shortName, size_t shortNameCapacity,
                                   char *description, size_t descriptionCapacity) {
    copyString(shortName, shortNameCapacity, "");
    copyString(description, descriptionCapacity, "");
    const ROMInfo *info = identify(data, size);
    if (info == nullptr || info->pairType != ROMInfo::Full) return X68MT32_ROM_UNKNOWN;
    int kind;
    switch (info->type) {
    case ROMInfo::Control: kind = X68MT32_ROM_CONTROL; break;
    case ROMInfo::PCM: kind = X68MT32_ROM_PCM; break;
    default: return X68MT32_ROM_UNKNOWN;
    }
    copyString(shortName, shortNameCapacity, info->shortName);
    copyString(description, descriptionCapacity, info->description);
    return kind;
}

extern "C" bool X68MT32_ROMsCompatible(const char *controlShortName, const char *pcmShortName) {
    if (controlShortName == nullptr || pcmShortName == nullptr) return false;
    const MachineConfiguration * const *machines = MachineConfiguration::getAllMachineConfigurations();
    for (; *machines != nullptr; machines++) {
        bool hasControl = false, hasPCM = false;
        for (const ROMInfo * const *rom = (*machines)->getCompatibleROMInfos(); *rom != nullptr; rom++) {
            if ((*rom)->pairType != ROMInfo::Full) continue;
            if ((*rom)->type == ROMInfo::Control && std::strcmp((*rom)->shortName, controlShortName) == 0) hasControl = true;
            if ((*rom)->type == ROMInfo::PCM && std::strcmp((*rom)->shortName, pcmShortName) == 0) hasPCM = true;
        }
        if (hasControl && hasPCM) return true;
    }
    return false;
}

extern "C" bool X68MT32_Load(const uint8_t *control, size_t controlSize,
                             const uint8_t *pcm, size_t pcmSize) {
    instance.unload();
    const ROMInfo *controlInfo = identify(control, controlSize);
    const ROMInfo *pcmInfo = identify(pcm, pcmSize);
    if (controlInfo == nullptr || controlInfo->type != ROMInfo::Control
        || pcmInfo == nullptr || pcmInfo->type != ROMInfo::PCM
        || !X68MT32_ROMsCompatible(controlInfo->shortName, pcmInfo->shortName)) {
        return false;
    }
    instance.controlData.assign(control, control + controlSize);
    instance.pcmData.assign(pcm, pcm + pcmSize);
    instance.controlFile = new ArrayFile(instance.controlData.data(), instance.controlData.size());
    instance.pcmFile = new ArrayFile(instance.pcmData.data(), instance.pcmData.size());
    const ROMInfo * const *full = ROMInfo::getFullROMInfos();
    instance.controlImage = ROMImage::makeROMImage(instance.controlFile, full);
    instance.pcmImage = ROMImage::makeROMImage(instance.pcmFile, full);
    if (!instance.openSynth()) {
        instance.unload();
        return false;
    }
    return true;
}

extern "C" void X68MT32_Unload(void) { instance.unload(); }

extern "C" uint32_t X68MT32_SampleRate(void) {
    return instance.synth != nullptr ? instance.synth->getStereoOutputSampleRate() : 0;
}

extern "C" bool X68MT32_Reset(void) {
    if (instance.synth == nullptr) return false;
    return instance.openSynth();
}

extern "C" bool X68MT32_Send(const uint8_t *bytes, size_t count) {
    if (instance.parser == nullptr) return false;
    if (bytes == nullptr || count == 0) return true;
    instance.report.overflowed = false;
    while (count > 0) {
        Bit32u chunk = count > 0x10000 ? 0x10000 : static_cast<Bit32u>(count);
        instance.parser->parseStream(bytes, chunk);
        bytes += chunk;
        count -= chunk;
    }
    return !instance.report.overflowed;
}

extern "C" bool X68MT32_Render(float *left, float *right, size_t frames) {
    if (instance.synth == nullptr || left == nullptr || right == nullptr) return false;
    // Use the integer renderer directly. Convert and split stereo in one pass,
    // matching Munt's own block boundaries even for long host renders.
    while (frames > 0) {
        const auto count = static_cast<Bit32u>(std::min<size_t>(frames, MAX_SAMPLES_PER_RUN));
        instance.synth->render(instance.interleaved, count);
        for (size_t i = 0; i < count; ++i) {
            left[i] = Synth::convertSample(instance.interleaved[i * 2]);
            right[i] = Synth::convertSample(instance.interleaved[i * 2 + 1]);
        }
        left += count;
        right += count;
        frames -= count;
    }
    publishedState.publish(instance.synth, instance.parser, instance.lateKeyShift);
    return true;
}

extern "C" bool X68MT32_GetDisplay(char *text, bool *midiMessageLED) {
    std::lock_guard<std::mutex> lock(publishedState.mutex);
    if (!publishedState.valid) return false;
    if (text != nullptr) std::memcpy(text, publishedState.text, sizeof(publishedState.text));
    if (midiMessageLED != nullptr) *midiMessageLED = publishedState.midiMessageLED;
    return true;
}

extern "C" bool X68MT32_GetParts(X68MT32PartState *parts) {
    std::lock_guard<std::mutex> lock(publishedState.mutex);
    if (!publishedState.valid) return false;
    if (parts != nullptr) std::memcpy(parts, publishedState.parts, sizeof(publishedState.parts));
    return true;
}
