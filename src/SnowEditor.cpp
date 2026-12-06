#include "SnowEditor.h"
#include "TkDataLayout.h"
#include "pryonix/main_data.h"
#include "synthLib/plugin.h"
#include "virusLib/romfile.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <random>

namespace snow
{
namespace
{
struct Edit
{
    const char* id;
    const char* label;
    int address, minimum, maximum;
};

constexpr Edit editParams[] = {
#define SNOW_PARAM(id, label, address, min, max, page) {#id, label, address, min, max},
#include "SnowParameters.inc"
#undef SNOW_PARAM
};
static_assert(std::size(editParams) == endEdit - firstEdit);
constexpr int pages[] = {0x70, 0x71, 0x6e, 0x6f};
constexpr int softOffsets[] = {190, 191, 284};
constexpr std::array<uint8_t, 4> stateId{'S', 'N', 'W', 1};
constexpr int actionIds[] = {selectPatch, scanFiles, importPatch, armStore, confirmStore, exportPatch,
                             randomPatch, addFavorite, removeFavorite, loadFavorite};
unsigned actionBit(int id)
{
    const auto action = std::find(std::begin(actionIds), std::end(actionIds), id);
    return action == std::end(actionIds) ? 0u : 1u << (action - std::begin(actionIds));
}
thread_local const Editor* publishing = nullptr;

void sendParameter(synthLib::Plugin& engine, int page, int part, int index, int value)
{
    synthLib::SMidiEvent event(synthLib::MidiEventSource::Internal);
    event.sysex = {0xf0, 0, 0x20, 0x33, 1, 0x10, uint8_t(page), uint8_t(part),
                   uint8_t(index), uint8_t(value), 0xf7};
    engine.addMidiEvent(event);
}

std::string numbered(int number, const std::string& title)
{
    char field[8]{};
    std::snprintf(field, sizeof field, "%03u", unsigned(number));
    return std::string(field) + " " + title;
}
}

Editor::Editor(mpc::Plugin& plugin) : plugin_(plugin)
{
    for (auto& pending : edits_) pending.store(-1);
    for (auto& pending : softEdits_) pending.store(-1);
#define SNOW_CONTROL(id, label, lower, upper, initial, automate, page) \
    { \
        auto definition = id == padFavBank ? mpc::choiceParam(#id, label, {"OFF", "1-16", "17-32", "33-48", "49-64"}) : \
            lower == 0 && upper == 1 && id != firmware ? \
            mpc::boolParam(#id, label, initial != 0) : mpc::intParam(#id, label, lower, upper, initial); \
        definition.automatable = automate; plugin_.addParam(definition); \
    }
#include "SnowControls.inc"
    for (const auto& edit : editParams)
        plugin_.addParam(mpc::intParam(edit.id, edit.label, edit.minimum, edit.maximum, edit.minimum));
#include "SnowActions.inc"
#undef SNOW_CONTROL
}

Editor::~Editor()
{
    stop_.store(true);
    ready_.store(false);
    captured_.notify_all();
    if (files_.joinable()) files_.join();
}

void Editor::start(fs::path directory)
{
    // Release packages live inside 'VST2 Plugins'. Native fixtures use their own directory.
    const auto parent = directory.parent_path();
    transferRoot_ = parent.filename() == "VST2 Plugins" ? parent.parent_path() : directory;
    files_ = std::thread([this, directory = std::move(directory)] {
        const auto primary = directory / "ostirus";
        const auto legacy = transferRoot_ / "OsTirusData";
        const bool migrated = tk_data::migrate(legacy, primary, ".migrated-user-library",
            {{"USER A", "banks/USER A"}, {"USER B", "banks/USER B"},
             {"USER C", "banks/USER C"}, {"USER D", "banks/USER D"}, {"Favorites", "Favorites"}});
        banksRoot_ = migrated ? primary / "banks" : legacy;
        favoritesRoot_ = (migrated ? primary : legacy) / "Favorites";
        ioLoop();
    });
}

void Editor::catalog(const virusLib::ROMFile& rom)
{
    // Gearmulator's first two banks are RAM copies of the first two ROM banks.
    std::vector<CatalogBank> banks;
    for (unsigned bankIndex = 0; bankIndex < rom.getNumSingleBanks() + 2; ++bankIndex)
    {
        CatalogBank bankData;
        const auto sourceBank = bankIndex < 2 ? bankIndex : bankIndex - 2;
        for (int slot = 0; slot < programs; ++slot)
        {
            Patch patch;
            if (rom.getSingle(sourceBank, slot, patch)) bankData[slot] = info(patch);
        }
        if (std::any_of(bankData.begin(), bankData.end(), [](const auto& item) { return !item.name.empty(); }))
            banks.push_back(std::move(bankData));
    }
    {
        std::lock_guard lock(data_);
        factory_ = std::move(banks);
    }
    refreshDisplay_.store(true);
}

void Editor::setSilently(int id, int value)
{
    const auto* previous = publishing;
    publishing = this;
    plugin_.set(id, value);
    publishing = previous;
}

void Editor::parameterChanged(int id, int value)
{
    if (publishing == this) return;
    if (id >= firstEdit && id < endEdit)
    {
        edits_[id - firstEdit].store(value);
        editsReady_.store(true);
    }
    else if (id >= soft1 && id <= soft3)
    {
        softEdits_[id - soft1].store(value);
        editsReady_.store(true);
    }
    else if (id == nameCharacter)
        nameEdit_.store((plugin_.getInt(namePosition) - 1) * 128 + value);
    else if (id == padFavBank)
        padFavourites_.setBank(value);
    else if (const auto action = actionBit(id))
    {
        if (value) actions_.fetch_or(action);
    }
    else if (id == bank || id == user || id == category || id == namePosition)
        refreshDisplay_.store(true);
}

bool Editor::PatchInfo::matches(int filter) const
{
    return !name.empty() && (filter == 0 || (filter == 23 ? cat1 == 0 && cat2 == 0 : cat1 == filter || cat2 == filter));
}

Editor::PatchInfo Editor::info(const Patch& patch)
{
    auto title = name(patch);
    return {title.empty() ? "Untitled" : std::move(title), patch[category1], patch[category2]};
}

Editor::PatchInfo Editor::programInfo(int userBank, int factoryBank, int slot) const
{
    if (slot < 0 || slot >= programs) return {};
    if (userBank > 0 && userBank <= userBanks)
    {
        const auto& patch = user_[userBank - 1][slot];
        return patch ? info(*patch) : PatchInfo{};
    }
    if (factory_.empty()) return {};
    return factory_[size_t(std::max(factoryBank - 1, 0)) % factory_.size()][slot];
}

std::vector<int> Editor::matchingSlots() const
{
    const auto filter = plugin_.getInt(category);
    const auto factoryBank = plugin_.getInt(bank);
    const auto userBank = plugin_.getInt(user);
    std::vector<int> slots;
    for (int slot = 0; slot < programs; ++slot)
        if (programInfo(userBank, factoryBank, slot).matches(filter)) slots.push_back(slot);
    return slots;
}

int Editor::browserSlot(int cursor) const
{
    const auto slots = matchingSlots();
    return cursor > 0 && size_t(cursor) <= slots.size() ? slots[cursor - 1] : -1;
}

int Editor::currentPresetKey() const
{
    const auto library = plugin_.getInt(user);
    const auto bankIndex = library > 0 ? factoryBanks + library - 1 : plugin_.getInt(bank) - 1;
    return bankIndex * programs + plugin_.getInt(program) - 1;
}

int Editor::favoriteKey(int cursor) const
{
    return cursor > 0 && size_t(cursor) <= favorites_.size() ? favorites_[cursor - 1] : -1;
}

Editor::PatchInfo Editor::favoriteInfo(int key) const
{
    if (key < 0 || key >= presetKeys) return {};
    const auto bankIndex = key / programs;
    return programInfo(std::max(0, bankIndex - factoryBanks + 1), bankIndex + 1, key % programs);
}

std::string Editor::programName(int slot) const
{
    std::lock_guard lock(data_);
    const auto entry = programInfo(plugin_.getInt(user), plugin_.getInt(bank), slot);
    if (!entry.name.empty()) return entry.name;
    return numbered(slot + 1, plugin_.getInt(user) ? "Empty" : "Patch");
}

std::string Editor::activeName() const
{
    {
        std::lock_guard lock(data_);
        if (current_) return name(*current_);
    }
    return programName(plugin_.getInt(program) - 1);
}

bool Editor::format(int id, int value, std::string& text) const
{
    if (id == program) text = programName(value - 1);
    else if (id == user) text = value ? std::string("USER ") + char('A' + value - 1) : "Factory";
    else if (id == destinationBank) text = std::string("USER ") + char('A' + value - 1);
    else if (id == category) text = value == 0 ? "All" : value == 23 ? "Uncategorized" : categoryName(value);
    else if (id == patchCategory1 || id == patchCategory2) text = categoryName(value);
    else if (id == inputMode) text = value == 0 ? "Off" : value == 1 ? "Dynamic" : "Static";
    else if (id == inputSelect) text = value == 0 ? "L" : value == 1 ? "L + R" : "R";
    else if (id >= softTarget1 && id <= softTarget3) text = value ? mainTargets[value].name : "Off";
    else if (id >= inputLeft && id <= outputRight) text = value ? std::to_string(value) + "%" : "Silence";
    else if (id == clip) text = value ? "CLIP" : "OK";
    else if (id == directSound || id == audioSend) text = value ? "On" : "Off";
    else if (id == browse || id == favoriteIndex || id == namePreview || id == nameCharacter || id == fileIndex || id == transferStatus ||
             id == armStore || id == confirmStore || id == destinationSlot)
    {
        std::lock_guard lock(data_);
        if (id == browse)
        {
            const auto slot = browserSlot(value);
            text = slot < 0 ? "No match" : numbered(slot + 1, programInfo(plugin_.getInt(user), plugin_.getInt(bank), slot).name);
        }
        else if (id == favoriteIndex)
        {
            const auto entry = favoriteInfo(favoriteKey(value));
            text = entry.name.empty() ? "No favorite" : numbered(value, entry.name);
        }
        else if (id == fileIndex)
            text = size_t(value) <= imports_.size() && value > 0 ? imports_[value - 1].filename().string() : "No file";
        else if (id == namePreview) text = hasDraft_ ? draftName_ : current_ ? name(*current_) : "";
        else if (id == nameCharacter)
        {
            const auto label = hasDraft_ ? draftName_ : current_ ? name(*current_) : std::string{};
            const auto position = size_t(plugin_.getInt(namePosition) - 1);
            text = position < label.size() ? std::string(1, label[position]) : "_";
        }
        else if (id == armStore || id == confirmStore) text = armedBank_ ? "Confirm" : "Idle";
        else if (id == destinationSlot)
        {
            const auto slot = programInfo(plugin_.getInt(destinationBank), 1, value - 1);
            text = numbered(value, slot.name.empty() ? "Empty" : slot.name);
        }
        else text = status_;
    }
    else if (id == selectPatch || id == scanFiles || id == importPatch || id == exportPatch) text = value ? "Wait" : "Ready";
    else return false;
    return true;
}

bool Editor::setPatchName(const char* label)
{
    if (!label) return false;
    std::string clean;
    for (int i = 0; label[i] && i < nameLength; ++i)
        clean += label[i] >= 32 && label[i] < 127 ? label[i] : ' ';
    {
        std::lock_guard lock(data_);
        draftName_ = std::move(clean);
        hasDraft_ = true;
    }
    refreshDisplay_.store(true);
    return true;
}

void Editor::publish(const Patch& patch)
{
    bool displayChanged;
    {
        std::lock_guard lock(data_);
        displayChanged = !current_ || name(*current_) != name(patch);
        current_ = patch;
    }
    for (size_t i = 0; i < std::size(editParams); ++i)
    {
        const auto& edit = editParams[i];
        const auto id = firstEdit + int(i);
        const auto value = std::clamp(int(patch[edit.address]), edit.minimum, edit.maximum);
        // Keep fractional host movement until it reaches the next integer step.
        if (edits_[i].load() < 0 && plugin_.getInt(id) != value)
        {
            setSilently(id, value);
            displayChanged = true;
        }
    }
    for (int i = 0; i < 3; ++i)
    {
        const auto target = mainTargets[patch[softOffsets[i]] & 127];
        if (target.offset >= 0 && target.offset < int(patch.size()) && softEdits_[i].load() < 0 &&
            plugin_.getInt(soft1 + i) != patch[target.offset])
        {
            setSilently(soft1 + i, patch[target.offset]);
            displayChanged = true;
        }
    }
    // A host edit already reached the display. Echoing it with a global refresh
    // can interrupt the host's relative Q-Link gesture.
    if (displayChanged) refreshDisplay();
}

std::optional<Patch> Editor::capture(bool refresh)
{
    std::unique_lock lock(data_);
    if (refresh && ready_.load())
    {
        const auto sequence = ++requestedCapture_;
        captured_.wait_for(lock, std::chrono::milliseconds(750),
            [this, sequence] { return finishedCapture_ >= sequence || stop_.load(); });
    }
    return staged_ ? staged_ : current_;
}

void Editor::save(std::vector<uint8_t>& out)
{
    if (const auto patch = capture(true))
    {
        const auto dump = makeDump(*patch);
        out.insert(out.end(), stateId.begin(), stateId.end());
        out.insert(out.end(), dump.begin(), dump.end());
    }
}

void Editor::load(const uint8_t* data, size_t size)
{
    if (size != stateId.size() + Dump{}.size() || !std::equal(stateId.begin(), stateId.end(), data)) return;
    if (auto patch = readDump(data + stateId.size(), size - stateId.size()))
    {
        for (auto& pending : edits_) pending.store(-1);
        for (auto& pending : softEdits_) pending.store(-1);
        std::lock_guard lock(data_);
        staged_ = *patch;
        stagedReady_.store(true);
    }
}

bool Editor::takeSelectionRequest() { return selectionRequested_.exchange(false); }
void Editor::requestSelection() { selectionRequested_.store(true); }

void Editor::beginStateLoad()
{
    padFavourites_.setBank(0);
    for (auto& pending : edits_) pending.store(-1);
    for (auto& pending : softEdits_) pending.store(-1);
    std::lock_guard lock(data_);
    staged_.reset();
    stagedReady_.store(false);
    current_.reset();
    hasDraft_ = false;
    armedBank_ = 0;
}

bool Editor::consumePadMidi(const mpc::MidiEvent& event, bool canRecall)
{
    return padFavourites_.midi(event.data, event.size, canRecall) != PadFavourites::MidiResult::Pass;
}

void Editor::apply(synthLib::Plugin& engine, const Patch& patch)
{
    synthLib::SMidiEvent event(synthLib::MidiEventSource::Internal);
    const auto dump = makeDump(patch);
    event.sysex.assign(dump.begin(), dump.end());
    engine.addMidiEvent(event);
    publish(patch);
    refreshBlocks_ = 3;
}

bool Editor::applySelection(synthLib::Plugin& engine, int userBank, int slot, bool selectionChanged)
{
    if (!selectionChanged && !stagedReady_.load()) return userBank != 0;
    std::optional<Patch> patch;
    {
        std::lock_guard lock(data_);
        patch.swap(staged_);
        stagedReady_.store(false);
        if (!patch && selectionChanged && userBank > 0 && usersLoaded_)
            patch = user_[userBank - 1][slot];
        userLoadPending_ = !patch && selectionChanged && userBank > 0 && !usersLoaded_;
        if (selectionChanged || patch) hasDraft_ = false;
    }
    if (patch)
    {
        apply(engine, *patch);
        return true;
    }
    if (selectionChanged)
    {
        refreshBlocks_ = 3;
        if (userBank) status("Empty user slot");
    }
    return userBank != 0;
}

void Editor::applyEdits(synthLib::Plugin& engine)
{
    if (!editsReady_.exchange(false)) return;
    for (size_t i = 0; i < edits_.size(); ++i)
    {
        const auto value = edits_[i].exchange(-1);
        if (value < 0) continue;
        const auto address = editParams[i].address;
        if (firstEdit + int(i) == arpMode)
            sendParameter(engine, 0x71, 64, 15, value);
        else
            sendParameter(engine, pages[address / 128], 64, address % 128, value);
        if (firstEdit + int(i) >= softTarget1 && firstEdit + int(i) <= softTarget3)
            refreshDisplay_.store(true);
        refreshBlocks_ = 3;
    }
    for (int i = 0; i < 3; ++i)
    {
        const auto value = softEdits_[i].exchange(-1);
        if (value < 0) continue;
        const auto& target = mainTargets[plugin_.getInt(softTarget1 + i)];
        if (!target.page) continue;
        sendParameter(engine, target.page, target.page == 115 ? 0 : 64,
                      target.index, std::min(value, target.max));
        refreshBlocks_ = 3;
    }
}

void Editor::serviceEngine(synthLib::Plugin& engine, bool rendered)
{
    unsigned request;
    {
        std::lock_guard lock(data_);
        request = requestedCapture_ > finishedCapture_ ? requestedCapture_ : 0;
    }
    if (!request && (!rendered || refreshBlocks_ == 0)) return;
    if (request && !rendered) applyEdits(engine);
    if (rendered && refreshBlocks_) --refreshBlocks_;
    // Fetch the edit buffer on the owning engine thread. Gearmulator includes
    // MIDI commands waiting at this boundary in its snapshot.
    std::vector<uint8_t> state;
    if (engine.getState(state, synthLib::StateTypeCurrentProgram))
        if (auto patch = currentSingle(state)) publish(*patch);
    if (request)
    {
        {
            std::lock_guard lock(data_);
            finishedCapture_ = request;
        }
        captured_.notify_all();
    }
}

void Editor::engineReady() { ready_.store(true); }

void Editor::status(std::string value)
{
    {
        std::lock_guard lock(data_);
        status_ = std::move(value);
    }
    refreshDisplay_.store(true);
}

void Editor::refreshFavorites()
{
    std::vector<int> entries;
    std::error_code error;
    const auto& folder = favoritesRoot_;
    for (fs::directory_iterator item(folder, error), end; !error && item != end; item.increment(error))
    {
        if (item->path().extension() != ".fav") continue;
        const auto stem = item->path().stem().string();
        int key = -1;
        const auto result = std::from_chars(stem.data(), stem.data() + stem.size(), key);
        if (result.ec == std::errc{} && result.ptr == stem.data() + stem.size() &&
            key >= 0 && key < presetKeys && std::to_string(key) == stem && item->is_regular_file(error))
            entries.push_back(key);
    }
    if (error && error != std::errc::no_such_file_or_directory) return;
    std::sort(entries.begin(), entries.end());
    std::lock_guard lock(data_);
    if (entries != favorites_)
    {
        favorites_ = std::move(entries);
        refreshDisplay();
    }
}

void Editor::changeFavorite(bool add)
{
    const int key = currentPresetKey();
    if (add)
    {
        std::lock_guard lock(data_);
        if (favoriteInfo(key).name.empty())
        {
            status_ = "Empty preset";
            refreshDisplay();
            return;
        }
    }
    const auto& folder = favoritesRoot_;
    const auto path = folder / (std::to_string(key) + ".fav");
    std::error_code error;
    if (add)
    {
        fs::create_directories(folder, error);
        const uint8_t version = 1;
        if (error || !writeFile(path, &version, 1))
        {
            status("Favorite write failed");
            return;
        }
    }
    else
    {
        fs::remove(path, error);
        if (error) { status("Favorite remove failed"); return; }
    }
    refreshFavorites();
    int cursor;
    {
        std::lock_guard lock(data_);
        const auto position = std::lower_bound(favorites_.begin(), favorites_.end(), key);
        cursor = std::max(1, std::min(int(position - favorites_.begin()) + 1, int(favorites_.size())));
    }
    setSilently(favoriteIndex, cursor);
    status(add ? "Favorite added" : "Favorite removed");
}

void Editor::runAction(int id)
{
    setSilently(id, 0);
    if (id == selectPatch || id == randomPatch)
    {
        int slot;
        {
            std::lock_guard lock(data_);
            if (id == randomPatch)
            {
                const auto slots = matchingSlots();
                if (slots.empty())
                {
                    status_ = "No match";
                    refreshDisplay();
                    return;
                }
                const auto current = std::find(slots.begin(), slots.end(), plugin_.getInt(program) - 1);
                const bool excludeCurrent = slots.size() > 1 && current != slots.end();
                static thread_local std::mt19937 generator(std::random_device{}());
                auto position = std::uniform_int_distribution<int>(0, int(slots.size()) - 1 - int(excludeCurrent))(generator);
                if (excludeCurrent && position >= current - slots.begin()) ++position;
                slot = slots[position];
                setSilently(browse, position + 1);
                if (slot == plugin_.getInt(program) - 1) return;
            }
            else slot = browserSlot(plugin_.getInt(browse));
        }
        if (slot >= 0)
        {
            plugin_.set(program, slot + 1);
            requestSelection();
            if (id == randomPatch) status("Random preset loaded");
        }
        return;
    }
    if (id == addFavorite || id == removeFavorite)
    {
        changeFavorite(id == addFavorite);
        return;
    }
    if (id == loadFavorite)
    {
        if (!recallFavorite(plugin_.getInt(favoriteIndex))) status("No favorite");
        return;
    }
    if (id == scanFiles)
    {
        const auto folder = transferFolder(transferRoot_, "OsTirusImport");
        auto files = importFiles(folder);
        const bool empty = files.empty();
        {
            std::lock_guard lock(data_);
            imports_ = std::move(files);
        }
        setSilently(fileIndex, 1);
        status(folder.empty() ? "No import folder" : empty ? "No patch files" : "Choose file");
        return;
    }
    if (id == importPatch)
    {
        fs::path path;
        {
            std::lock_guard lock(data_);
            const auto index = size_t(plugin_.getInt(fileIndex) - 1);
            if (index < imports_.size()) path = imports_[index];
        }
        const auto patch = path.empty() ? std::nullopt : readFile(path);
        if (patch)
        {
            std::lock_guard lock(data_);
            staged_ = *patch;
            stagedReady_.store(true);
        }
        status(patch ? "Patch loaded" : "Invalid Single");
        return;
    }
    if (id == armStore)
    {
        std::lock_guard lock(data_);
        armedBank_ = plugin_.getInt(destinationBank);
        armedSlot_ = plugin_.getInt(destinationSlot) - 1;
        status_ = "Confirm store";
        refreshDisplay_.store(true);
        return;
    }
    if (id == exportPatch)
    {
        const auto patch = capture(true);
        const auto folder = transferFolder(transferRoot_, "OsTirusExport");
        const auto success = patch && writePatchPair(folder, plugin_.getInt(program) - 1, *patch);
        status(success ? "Patch exported" : folder.empty() ? "No export folder" : "Export failed");
        return;
    }
    if (id == confirmStore)
    {
        const auto targetBank = plugin_.getInt(destinationBank);
        const auto targetSlot = plugin_.getInt(destinationSlot) - 1;
        std::string label;
        bool rename;
        {
            std::lock_guard lock(data_);
            const bool confirmed = armedBank_ == targetBank && armedSlot_ == targetSlot;
            armedBank_ = 0;
            if (!confirmed)
            {
                status_ = "Arm store first";
                refreshDisplay_.store(true);
                return;
            }
            rename = hasDraft_;
            label = draftName_;
        }
        auto patch = capture(true);
        if (!patch) { status("No active patch"); return; }
        if (rename) setName(*patch, label);
        const auto path = userSlot(banksRoot_, targetBank, targetSlot);
        std::error_code error;
        fs::create_directories(path.parent_path(), error);
        const auto dump = makeDump(*patch);
        if (error || !writeFile(path, dump.data(), dump.size())) { status("Store failed"); return; }
        {
            std::lock_guard lock(data_);
            user_[targetBank - 1][targetSlot] = *patch;
            hasDraft_ = false;
        }
        status("Patch stored");
    }
}

bool Editor::recallFavorite(int cursor)
{
    int key;
    {
        std::lock_guard lock(data_);
        key = favoriteKey(cursor);
        if (favoriteInfo(key).name.empty()) return false;
    }
    const int bankIndex = key / programs;
    if (bankIndex < factoryBanks) plugin_.set(bank, bankIndex + 1);
    plugin_.set(user, std::max(0, bankIndex - factoryBanks + 1));
    plugin_.set(program, key % programs + 1);
    setSilently(favoriteIndex, cursor);
    requestSelection();
    status("Favorite loaded");
    return true;
}

void Editor::ioLoop()
{
    try
    {
        std::array<UserBank, userBanks> library;
        for (int bankIndex = 0; bankIndex < userBanks; ++bankIndex)
            for (int slot = 0; slot < programs && !stop_.load(); ++slot)
                library[bankIndex][slot] = readFile(userSlot(banksRoot_, bankIndex + 1, slot));
        {
            std::lock_guard lock(data_);
            user_ = std::move(library);
            usersLoaded_ = true;
            if (userLoadPending_) selectionRequested_.store(true);
        }
        auto nextFavoritesRefresh = std::chrono::steady_clock::now();
        while (!stop_.load())
        {
            const auto now = std::chrono::steady_clock::now();
            if (now >= nextFavoritesRefresh)
            {
                refreshFavorites();
                nextFavoritesRefresh = now + std::chrono::seconds(1);
            }
            const auto nameChange = nameEdit_.exchange(-1);
            if (nameChange >= 0)
            {
                std::lock_guard lock(data_);
                if (!hasDraft_) draftName_ = current_ ? name(*current_) : std::string{};
                draftName_.resize(nameLength, ' ');
                draftName_[nameChange / 128] = char(nameChange % 128);
                hasDraft_ = true;
                refreshDisplay_.store(true);
            }
            const auto actions = actions_.exchange(0);
            for (const auto id : actionIds)
                if (actions & actionBit(id))
                {
                    try { runAction(id); }
                    catch (const std::exception&) { status("File operation failed"); }
                }
            if (padFavourites_.pending())
            {
                auto lock = lockPadRecall();
                if (const auto slot = padFavourites_.take(); slot >= 0)
                    recallFavorite(slot + 1);
            }
            if (refreshDisplay_.exchange(false)) plugin_.requestDisplayUpdate();
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }
    catch (const std::exception&) { status("Library unavailable"); }
}
}
