#pragma once

#include "SnowPatches.h"
#include "mpc_plugin.h"
#include "pad_favourites.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace synthLib { class Plugin; }
namespace virusLib { class ROMFile; }

namespace snow
{
enum Parameter : int
{
#define SNOW_CONTROL(id, label, min, max, initial, automatable, page) id,
#include "SnowControls.inc"
#undef SNOW_CONTROL
    firstEdit,
    editStart = firstEdit - 1,
#define SNOW_PARAM(id, label, address, min, max, page) id,
#include "SnowParameters.inc"
#undef SNOW_PARAM
    endEdit,
    lastEdit = endEdit - 1,
#define SNOW_CONTROL(id, label, min, max, initial, automatable, page) id,
#include "SnowActions.inc"
#undef SNOW_CONTROL
    parameterCount
};

class Editor
{
public:
    explicit Editor(mpc::Plugin& plugin);
    ~Editor();
    void start(fs::path pluginDirectory);
    void catalog(const virusLib::ROMFile& rom);
    void parameterChanged(int id, int value);
    bool format(int id, int value, std::string& text) const;
    std::string programName(int index) const;
    std::string activeName() const;
    bool setPatchName(const char* label);
    void save(std::vector<uint8_t>& out);
    void load(const uint8_t* data, size_t size);
    std::unique_lock<std::mutex> lockPadRecall() { return std::unique_lock(padRecallMutex_); }
    void beginStateLoad();
    bool consumePadMidi(const mpc::MidiEvent& event, bool canRecall);
    void requestSelection();
    bool takeSelectionRequest();
    bool applySelection(synthLib::Plugin& engine, int userBank, int programIndex, bool selectionChanged);
    void applyEdits(synthLib::Plugin& engine);
    void serviceEngine(synthLib::Plugin& engine, bool rendered);
    void engineReady();
    void refreshDisplay() { refreshDisplay_.store(true, std::memory_order_relaxed); }

private:
    struct PatchInfo
    {
        std::string name;
        uint8_t cat1 = 0, cat2 = 0;
        bool matches(int filter) const;
    };
    using CatalogBank = std::array<PatchInfo, programs>;
    using UserBank = std::array<std::optional<Patch>, programs>;
    static PatchInfo info(const Patch& patch);
    PatchInfo programInfo(int userBank, int factoryBank, int slot) const;
    int browserSlot(int cursor) const;
    std::vector<int> matchingSlots() const;
    int currentPresetKey() const;
    int favoriteKey(int cursor) const;
    PatchInfo favoriteInfo(int key) const;
    void refreshFavorites();
    void changeFavorite(bool add);
    bool recallFavorite(int cursor);
    void publish(const Patch& patch);
    void apply(synthLib::Plugin& engine, const Patch& patch);
    std::optional<Patch> capture(bool refresh);
    void ioLoop();
    void runAction(int id);
    void status(std::string text);
    void setSilently(int id, int value);

    mpc::Plugin& plugin_;
    fs::path transferRoot_, banksRoot_, favoritesRoot_;
    std::atomic<bool> stop_{false}, ready_{false}, refreshDisplay_{false};
    std::atomic<bool> selectionRequested_{false};
    std::atomic<bool> stagedReady_{false};
    std::atomic<bool> editsReady_{false};
    std::atomic<unsigned> actions_{0};
    std::atomic<int> nameEdit_{-1};
    std::array<std::atomic<int>, endEdit - firstEdit> edits_{};
    std::array<std::atomic<int>, 3> softEdits_{};
    std::thread files_;
    PadFavourites padFavourites_;
    std::mutex padRecallMutex_;

    mutable std::mutex data_;
    std::condition_variable captured_;
    std::vector<CatalogBank> factory_;
    std::array<UserBank, userBanks> user_{};
    std::vector<fs::path> imports_;
    std::vector<int> favorites_;
    std::optional<Patch> current_, staged_;
    std::string draftName_, status_ = "Ready";
    bool hasDraft_ = false, usersLoaded_ = false, userLoadPending_ = false;
    int armedBank_ = 0, armedSlot_ = -1;
    unsigned requestedCapture_ = 0, finishedCapture_ = 0;
    int refreshBlocks_ = 0;
};
}
