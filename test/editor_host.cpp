#include "SnowEditor.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace
{
using namespace snow;
using namespace std::chrono_literals;

std::atomic<unsigned> displayUpdates{0};
VstIntPtr processLevel = 4;
VstTimeInfo transport{};

void check(bool ok, const char* message)
{
    if (!ok) { std::cerr << "FAIL " << message << '\n'; std::exit(1); }
    std::cout << "PASS " << message << '\n';
}

VstIntPtr host(AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    if (opcode == audioMasterVersion) return 2400;
    if (opcode == audioMasterGetCurrentProcessLevel) return processLevel;
    if (opcode == audioMasterGetTime) return reinterpret_cast<VstIntPtr>(&transport);
    if (opcode == audioMasterUpdateDisplay) displayUpdates.fetch_add(1, std::memory_order_relaxed);
    return 0;
}

struct TestPlugin
{
    AEffect* effect;
    VstIntPtr call(int op, int index = 0, VstIntPtr value = 0, void* pointer = nullptr, float opt = 0)
    { return effect->dispatcher(effect, op, index, value, pointer, opt); }

    void set(int id, int value, int min, int max)
    { effect->setParameter(effect, id, float(value - min) / (max - min)); }

    void midi(char status, char note, char value)
    {
        VstMidiEvent event{};
        event.type = kVstMidiType;
        event.byteSize = sizeof(event);
        event.midiData[0] = status;
        event.midiData[1] = note;
        event.midiData[2] = value;
        VstEvents events{};
        events.numEvents = 1;
        events.events[0] = reinterpret_cast<VstEvent*>(&event);
        call(effProcessEvents, 0, 0, &events);
    }

    std::string text(int id)
    {
        std::array<char, 96> label{};
        call(effGetParamDisplay, id, 0, label.data());
        return label.data();
    }

    std::string preset(int slot)
    {
        std::array<char, 96> label{};
        call(effGetProgramNameIndexed, slot, 0, label.data());
        return label.data();
    }

    float pump(int blocks, float input = 0, float* peak = nullptr)
    {
        std::array<float, 128> leftIn, rightIn, leftOut{}, rightOut{};
        leftIn.fill(input);
        rightIn.fill(-input * 0.5f);
        float* inputs[] = {leftIn.data(), rightIn.data()};
        float* outputs[] = {leftOut.data(), rightOut.data()};
        for (int i = 0; i < blocks; ++i)
        {
            effect->processReplacing(effect, inputs, outputs, 128);
            if (peak)
                for (std::size_t sample = 0; sample < leftOut.size(); ++sample)
                    *peak = std::max({*peak, std::abs(leftOut[sample]), std::abs(rightOut[sample])});
            std::this_thread::sleep_for(2ms);
        }
        return leftOut.back();
    }

    std::vector<uint8_t> chunk()
    {
        void* data = nullptr;
        const auto size = call(effGetChunk, 0, 0, &data);
        if (!data || size <= 0) return {};
        const auto* raw = static_cast<const uint8_t*>(data);
        return {raw, raw + size};
    }

    void restore(std::vector<uint8_t>& state)
    { check(call(effSetChunk, 0, state.size(), state.data()) != 0, "project restore accepted"); }
};

AEffect* openPlugin(const fs::path& path)
{
#if defined(_WIN32)
    const auto library = LoadLibraryW(path.c_str());
    const auto entry = library ? reinterpret_cast<AEffect* (*)(audioMasterCallback)>(
        GetProcAddress(library, "VSTPluginMain")) : nullptr;
#else
    const auto library = dlopen(path.c_str(), RTLD_NOW);
    const auto entry = library ? reinterpret_cast<AEffect* (*)(audioMasterCallback)>(
        dlsym(library, "VSTPluginMain")) : nullptr;
#endif
    return entry ? entry(&host) : nullptr;
}

std::optional<Patch> embeddedPatch(const std::vector<uint8_t>& chunk)
{
    const uint8_t id[] = {'S', 'N', 'W', 1};
    const auto found = std::search(chunk.begin(), chunk.end(), std::begin(id), std::end(id));
    if (found == chunk.end() || chunk.end() - found != 528) return {};
    return readDump(&*(found + 4), 524);
}
}

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 4) return 64;
    const auto path = fs::absolute(argv[1]);
    const auto binaryFolder = path.parent_path();
    const auto root = binaryFolder.filename() == "VST" ? binaryFolder.parent_path() : binaryFolder;
    const auto parent = root.parent_path();
    const auto transferRoot = parent.filename() == "VST2 Plugins" ? parent.parent_path() : root;
    TestPlugin plugin{openPlugin(path)};
    check(plugin.effect != nullptr, "VST entry point");
    check(plugin.effect && plugin.effect->uniqueID == MPC_FOURCC('O', 'T', 'S', 'n') &&
          plugin.effect->numInputs == 2 && plugin.effect->numPrograms == 128, "legacy UID, stereo input and host preset count");
    plugin.call(effOpen);
    plugin.call(effSetSampleRate, 0, 0, nullptr, 44100);
    plugin.call(effSetBlockSize, 0, 128);
    plugin.call(effMainsChanged, 0, 1);
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    while (plugin.text(firmware) != "Snow ready" && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(25ms);
    check(plugin.text(firmware) == "Snow ready", "Snow firmware booted");
    check(plugin.preset(1) != "002 Patch", "factory name read from ROM");
    if (argc == 4)
    {
        std::ifstream projectFile(argv[3], std::ios::binary);
        std::vector<uint8_t> legacyProject{std::istreambuf_iterator<char>(projectFile), {}};
        const auto legacyPatch = embeddedPatch(legacyProject);
        check(legacyPatch.has_value(), "read the Single from an older MPC project");
        plugin.set(padFavBank, 1, 0, 4);
        plugin.restore(legacyProject);
        plugin.pump(24);
        check(embeddedPatch(plugin.chunk()) == legacyPatch && plugin.text(padFavBank) == "OFF",
              "older MPC project restores the exact Single with Pad Favourites Off");

        const auto deadline = std::chrono::steady_clock::now() + 2s;
        while (plugin.text(favoriteIndex) == "No favorite" && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(20ms);
        check(plugin.text(favoriteIndex) != "No favorite", "read the favorite file saved by the earlier build");
        processLevel = 2;
        plugin.set(padFavBank, 1, 0, 4);
        plugin.midi(0x90, 24, 100);
        plugin.pump(24);
        plugin.midi(0x80, 24, 0);
        plugin.pump(12);
        check(plugin.call(effGetProgram) == 48 &&
              std::abs(plugin.effect->getParameter(plugin.effect, bank) - 2.f / 49) < 0.0001f,
              "pad 1 loads the earlier favorite at Factory bank 3 program 49");
        plugin.set(padFavBank, 0, 0, 4);
        plugin.set(removeFavorite, 1, 0, 1);
        plugin.pump(24);
        check(plugin.text(favoriteIndex) == "No favorite", "remove the legacy favorite from the disposable fixture");
        processLevel = 4;
    }
    if (argc >= 3)
    {
        TestPlugin legacy{openPlugin(fs::absolute(argv[2]))};
        check(legacy.effect != nullptr && legacy.effect->numParams == 5, "original 0.1.0 module");
        legacy.set(bank, 3, 1, 50);
        legacy.set(program, 3, 1, 128);
        legacy.set(pan, 21, 0, 127);
        legacy.set(level, 72, 0, 100);
        auto legacyProject = legacy.chunk();
        legacy.call(effClose);
        plugin.restore(legacyProject);
        plugin.pump(24);
        check(plugin.call(effGetProgram) == 2 &&
              std::abs(plugin.effect->getParameter(plugin.effect, bank) - 2.f / 49) < 0.0001f &&
              std::abs(plugin.effect->getParameter(plugin.effect, pan) - 21.f / 127) < 0.0001f &&
              std::abs(plugin.effect->getParameter(plugin.effect, level) - 0.72f) < 0.0001f,
              "0.1.0 patch selection, pan and level restored");
        plugin.set(level, 100, 0, 100);
    }
    plugin.pump(24);
    const auto original = embeddedPatch(plugin.chunk());
    check(original.has_value(), "project includes a checksummed Single edit buffer");
    plugin.set(osc1Mode, 1, 0, 7);
    plugin.pump(20);
    const auto turnOscMode = [&](float step) {
        for (int tick = 0; tick < 10; ++tick)
        {
            const auto position = plugin.effect->getParameter(plugin.effect, osc1Mode);
            plugin.effect->setParameter(plugin.effect, osc1Mode, position + step);
            plugin.pump(6);
        }
    };
    turnOscMode(1.f / 127);
    const auto modeUp = embeddedPatch(plugin.chunk());
    check(modeUp && (*modeUp)[286] == 2, "small positive encoder ticks reach the next oscillator mode");
    turnOscMode(-1.f / 127);
    const auto modeDown = embeddedPatch(plugin.chunk());
    check(modeDown && (*modeDown)[286] == 1, "small negative encoder ticks reach the previous oscillator mode");
    plugin.set(osc1Mode, (*original)[286], 0, 7);
    plugin.set(cutoff1, 47, 0, 127);
    plugin.set(cutoff2, 63, 0, 127);
    plugin.pump(48);
    const unsigned beforeCutoffTurns = displayUpdates.load(std::memory_order_relaxed);
    const auto turnCutoffs = [&](float step) {
        for (int tick = 0; tick < 8; ++tick)
        {
            for (const int id : {cutoff1, cutoff2})
            {
                const auto position = plugin.effect->getParameter(plugin.effect, id);
                plugin.effect->setParameter(plugin.effect, id, position + step);
            }
            plugin.pump(6);
        }
        return embeddedPatch(plugin.chunk());
    };
    const auto cutoffsUp = turnCutoffs(1.f / 127);
    check(cutoffsUp && (*cutoffsUp)[40] == 55 && (*cutoffsUp)[41] == 71,
          "positive relative ticks raise both cutoffs");
    const auto cutoffsDown = turnCutoffs(-1.f / 127);
    check(cutoffsDown && (*cutoffsDown)[40] == 47 && (*cutoffsDown)[41] == 63,
          "negative relative ticks lower both cutoffs");
    plugin.pump(24);
    check(displayUpdates.load(std::memory_order_relaxed) == beforeCutoffTurns,
          "cutoff readback does not refresh the whole host display");
    plugin.set(cutoff2, (*original)[41], 0, 127);
    plugin.pump(20);
    const int cutoff = ((*original)[40] + 37) % 128;
    plugin.set(cutoff1, cutoff, 0, 127);
    plugin.pump(20);
    auto project = plugin.chunk();
    const auto edited = embeddedPatch(project);
    check(edited && (*edited)[40] == cutoff, "filter edit reached Snow and was serialized");
    plugin.call(effSetProgram, 0, 8);
    plugin.pump(15);
    plugin.restore(project);
    plugin.pump(24);
    check(embeddedPatch(plugin.chunk()) == edited, "complete edited Single survives restore");

    plugin.midi(0x90, 60, 110);
    plugin.midi(0xb0, 64, 127);
    plugin.pump(48);
    plugin.midi(0x80, 60, 0);
    plugin.pump(32);
    float sustained = 0;
    plugin.pump(24, 0, &sustained);
    check(sustained > 0.001f, "released note still sounds with sustain held");
    check(plugin.call(effCanBeAutomated, panic) == 0, "PANIC is not automatable");
    plugin.set(panic, 1, 0, 1);
    check(plugin.effect->getParameter(plugin.effect, panic) == 0, "PANIC returns to Off");
    plugin.pump(32);
    float silenced = 0;
    plugin.pump(24, 0, &silenced);
    check(silenced < sustained * 0.01f, "PANIC silences the held note");
    check(embeddedPatch(plugin.chunk()) == edited, "PANIC preserves the edited Single");
    plugin.midi(0x90, 65, 110);
    float replayed = 0;
    plugin.pump(48, 0, &replayed);
    check(replayed > 0.001f, "a new note sounds after PANIC");
    plugin.set(panic, 1, 0, 1);
    plugin.pump(32);
    silenced = 0;
    plugin.pump(24, 0, &silenced);
    check(silenced < replayed * 0.01f, "PANIC works on a second press");

    const auto previousProgram = plugin.call(effGetProgram);
    plugin.set(randomPatch, 1, 0, 1);
    plugin.pump(24);
    check(plugin.call(effGetProgram) != previousProgram &&
          plugin.effect->getParameter(plugin.effect, randomPatch) == 0, "RANDOM loads another preset and resets the button");
    const auto randomPreset = embeddedPatch(plugin.chunk());
    check(randomPreset.has_value(), "RANDOM loads the Single into the engine");
    const auto filter = (*randomPreset)[category1] ? (*randomPreset)[category1] :
                        (*randomPreset)[category2] ? (*randomPreset)[category2] : 23;
    plugin.set(category, filter, 0, 23);
    plugin.set(randomPatch, 1, 0, 1);
    plugin.pump(24);
    const auto filtered = embeddedPatch(plugin.chunk());
    check(filtered && (filter == 23 ? !(*filtered)[category1] && !(*filtered)[category2] :
          (*filtered)[category1] == filter || (*filtered)[category2] == filter), "RANDOM respects the current category");
    const auto factoryFavorite = plugin.call(effGetProgram);
    const auto factoryFavoriteName = plugin.preset(int(factoryFavorite));
    plugin.set(addFavorite, 1, 0, 1);
    plugin.pump(24);
    plugin.set(addFavorite, 1, 0, 1);
    plugin.pump(24);
    check(plugin.text(favoriteIndex).find(factoryFavoriteName) != std::string::npos, "+FAV adds the factory preset");
    plugin.set(favoriteIndex, 2, 1, presetKeys);
    check(plugin.text(favoriteIndex) == "No favorite", "adding the same preset twice creates one favorite");
    plugin.restore(project);
    plugin.pump(24);

    std::array<char, 16> userLabel{"QA Snow"};
    check(plugin.call(effString2Parameter, namePreview, 0, userLabel.data()) != 0, "patch name can be entered");
    plugin.set(destinationBank, 4, 1, 4);
    plugin.set(destinationSlot, 128, 1, 128);
    const auto slot = userSlot(root / "ostirus" / "banks", 4, 127);
    const auto before = readFile(slot);
    plugin.set(confirmStore, 1, 0, 1);
    plugin.pump(20);
    check(readFile(slot) == before, "unarmed write leaves the USER slot untouched");
    plugin.set(armStore, 1, 0, 1);
    std::this_thread::sleep_for(40ms);
    plugin.set(confirmStore, 1, 0, 1);
    for (int i = 0; i < 10; ++i)
    {
        plugin.pump(8);
        if (const auto stored = readFile(slot); stored && name(*stored) == "QA Snow") break;
    }
    const auto stored = readFile(slot);
    check(stored && name(*stored) == "QA Snow" && (*stored)[40] == cutoff, "confirmed write to USER D 128");
    plugin.set(user, 4, 0, 4);
    plugin.set(category, (*stored)[category1] ? (*stored)[category1] : 23, 0, 23);
    if ((*stored)[category1] || !(*stored)[category2])
    {
        plugin.set(browse, 1, 1, 128);
        check(plugin.text(browse).find("QA Snow") != std::string::npos, "USER browser filters by patch category");
        plugin.set(selectPatch, 1, 0, 1);
        plugin.pump(24);
        check(plugin.call(effGetProgram) == 127, "Load Patch selects the filtered slot");
    }
    plugin.call(effSetProgram, 0, 127);
    plugin.pump(24);
    check(plugin.preset(127) == "QA Snow", "VST preset menu follows the selected USER bank");
    check(embeddedPatch(plugin.chunk()) == stored, "USER patch loads into the edit buffer");

    plugin.set(category, 0, 0, 23);
    plugin.set(randomPatch, 1, 0, 1);
    plugin.pump(24);
    check(plugin.call(effGetProgram) == 127 && embeddedPatch(plugin.chunk()) == stored,
          "RANDOM retains the only filled USER slot");
    plugin.set(addFavorite, 1, 0, 1);
    plugin.pump(24);
    check(plugin.text(favoriteIndex).find("QA Snow") != std::string::npos, "+FAV adds the USER preset");
    {
        TestPlugin reopened{openPlugin(path)};
        check(reopened.effect != nullptr, "open another instance with saved favorites");
        const auto limit = std::chrono::steady_clock::now() + 10s;
        reopened.set(favoriteIndex, 2, 1, presetKeys);
        while (reopened.text(favoriteIndex).find("QA Snow") == std::string::npos &&
               std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(20ms);
        check(reopened.text(favoriteIndex).find("QA Snow") != std::string::npos, "a new instance reads saved favorites");
        reopened.call(effClose);
    }
    plugin.set(favoriteIndex, 1, 1, presetKeys);
    plugin.set(loadFavorite, 1, 0, 1);
    plugin.pump(24);
    check(plugin.call(effGetProgram) == factoryFavorite && plugin.effect->getParameter(plugin.effect, user) == 0 &&
          embeddedPatch(plugin.chunk()) == filtered, "Load Fav switches from USER to the saved factory preset");
    plugin.set(favoriteIndex, 2, 1, presetKeys);
    plugin.set(loadFavorite, 1, 0, 1);
    plugin.pump(24);
    check(plugin.call(effGetProgram) == 127 && embeddedPatch(plugin.chunk()) == stored, "Load Fav returns to the saved USER slot");
    check(plugin.call(effCanBeAutomated, padFavBank) == 0 && plugin.text(padFavBank) == "OFF",
          "Pad Favourites starts off and is not automatable");
    const auto pressPad = [&](int note) {
        plugin.midi(0x90, note, 100);
        plugin.pump(24);
        plugin.midi(0x80, note, 0);
        plugin.pump(12);
    };
    const auto waitForRecall = [&](const auto& recalled) {
        const auto limit = std::chrono::steady_clock::now() + 2s;
        while (!recalled())
        {
            if (std::chrono::steady_clock::now() >= limit) return false;
            plugin.pump(8);
        }
        return true;
    };
    processLevel = 2;
    pressPad(24);
    check(plugin.call(effGetProgram) == 127, "pad 1 plays normally with the mode Off");
    plugin.set(padFavBank, 1, 0, 4);
    pressPad(24);
    check(waitForRecall([&] {
        return plugin.call(effGetProgram) == factoryFavorite &&
               plugin.text(favoriteIndex).find(factoryFavoriteName) != std::string::npos &&
               embeddedPatch(plugin.chunk()) == filtered;
    }), "pad 1 recalls the existing factory favorite and updates the cursor");
    pressPad(25);
    check(waitForRecall([&] {
        return plugin.call(effGetProgram) == 127 &&
               plugin.text(favoriteIndex).find("QA Snow") != std::string::npos &&
               embeddedPatch(plugin.chunk()) == stored;
    }), "pad 2 recalls the existing USER favorite");
    pressPad(26);
    check(embeddedPatch(plugin.chunk()) == stored, "empty pad 3 keeps the loaded USER patch");
    plugin.set(padFavBank, 2, 0, 4);
    pressPad(24);
    check(plugin.call(effGetProgram) == 127, "pad 1 in the next range does not recall favorite 1");
    plugin.set(padFavBank, 1, 0, 4);
    transport.flags = kVstTransportPlaying;
    pressPad(24);
    transport.flags = 0;
    check(embeddedPatch(plugin.chunk()) == stored, "running transport leaves the favorite unchanged");
    processLevel = 4;
    pressPad(24);
    check(embeddedPatch(plugin.chunk()) == stored, "offline render leaves the favorite unchanged");
    auto armedProject = plugin.chunk();
    plugin.set(padFavBank, 4, 0, 4);
    plugin.restore(armedProject);
    plugin.pump(24);
    check(plugin.text(padFavBank) == "OFF" && embeddedPatch(plugin.chunk()) == stored,
          "project reload resets Pad Favourites and restores the edited Single");
    plugin.set(removeFavorite, 1, 0, 1);
    plugin.pump(24);
    check(plugin.text(favoriteIndex).find(factoryFavoriteName) != std::string::npos && readFile(slot) == stored,
          "-FAV removes the USER favorite and preserves the patch file");
    plugin.set(favoriteIndex, 2, 1, presetKeys);
    check(plugin.text(favoriteIndex) == "No favorite", "removed favorite is absent from the list");

    const auto exportFolder = transferRoot / "OsTirusExport";
    const auto importFolder = transferRoot / "OsTirusImport";
    fs::create_directories(exportFolder);
    fs::create_directories(importFolder);
    plugin.set(exportPatch, 1, 0, 1);
    const auto midiFile = exportFolder / "128 QA Snow.mid";
    const auto rawFile = exportFolder / "128 QA Snow.syx";
    for (int i = 0; i < 10 && (readFile(midiFile) != stored || readFile(rawFile) != stored); ++i) plugin.pump(8);
    check(readFile(midiFile) == stored && readFile(rawFile) == stored, "SMF and SysEx export round-trip");
    auto invalid = makeDump(*stored);
    invalid[100] ^= 1;
    check(!parseFile({invalid.begin(), invalid.end()}), "changed SysEx checksum rejected");
    const auto importBytes = makeMidi(makeDump(*stored));
    check(writeFile(importFolder / "test.mid", importBytes.data(), importBytes.size()), "prepare disposable import file");
    plugin.set(user, 0, 0, 4);
    plugin.call(effSetProgram, 0, 1);
    plugin.pump(20);
    plugin.set(scanFiles, 1, 0, 1);
    std::this_thread::sleep_for(100ms);
    plugin.set(importPatch, 1, 0, 1);
    plugin.pump(40);
    check(embeddedPatch(plugin.chunk()) == stored, "import through plugin UI commands");
    plugin.set(directSound, 1, 0, 1);
    check(std::abs(plugin.pump(32, 0.25f) - 0.25f) < 0.0001f, "direct monitor from host stereo input");
    plugin.pump(24, 1.1f);
    check(plugin.effect->getParameter(plugin.effect, clip) > 0.5f, "post-level clip meter trips");
    plugin.call(effMainsChanged, 0, 0);
    plugin.call(effClose);
    return 0;
}
