#include "SnowPatches.h"
#include "synthLib/midi/midiFile.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <sstream>
#include <string_view>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace snow
{
namespace
{
constexpr std::array<uint8_t, 5> prefix{0xf0, 0, 0x20, 0x33, 1};
constexpr size_t maxFileSize = 4 * 1024 * 1024;
constexpr const char* categories[] = {
    "None", "Lead", "Bass", "Pad", "Decay", "Pluck", "Acid", "Classic", "Arp",
    "Effects", "Drums", "Percussion", "Input", "Vocoder", "Favourite 1",
    "Favourite 2", "Favourite 3", "Organ", "Piano", "Strings", "FM", "Digital", "Atomizer"
};
uint8_t checksum(const uint8_t* begin, const uint8_t* end)
{
    unsigned sum = 0;
    for (; begin != end; ++begin) sum += *begin;
    return sum & 127;
}

bool singleHeader(const uint8_t* data, size_t size)
{
    return size >= 9 && std::equal(prefix.begin(), prefix.end(), data) && data[6] == 0x10;
}

std::string extension(const fs::path& path)
{
    auto ext = path.extension().string();
    for (auto& c : ext) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return ext;
}

fs::path searchRoot(const fs::path& root, const char* name)
{
    std::error_code error;
    const auto direct = root / name;
    if (fs::is_directory(direct, error) && !fs::is_symlink(direct, error)) return direct;
    fs::recursive_directory_iterator item(root, fs::directory_options::skip_permission_denied, error), end;
    fs::path selected;
    int depth = 4;
    for (; item != end; item.increment(error))
    {
        const auto candidate = item->path();
        const auto leaf = candidate.filename().string();
        if (item.depth() >= depth || leaf.empty() || leaf[0] == '.' || leaf == "VST2 Plugins" ||
            leaf == "System Volume Information" || leaf == "$RECYCLE.BIN")
        {
            item.disable_recursion_pending();
            continue;
        }
        if (leaf == name && item->is_directory(error) && !item->is_symlink(error))
        {
            selected = candidate;
            depth = item.depth();
            item.disable_recursion_pending();
        }
    }
    return selected;
}
}

const char* categoryName(int index)
{
    return index >= 0 && index < int(std::size(categories)) ? categories[index] : "Other";
}

std::string name(const Patch& patch)
{
    std::string result;
    for (int i = 0; i < nameLength; ++i)
    {
        const auto c = patch[nameStart + i];
        result += c >= 32 && c < 127 ? char(c) : ' ';
    }
    while (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}

void setName(Patch& patch, const std::string& value)
{
    for (int i = 0; i < nameLength; ++i)
    {
        const auto c = i < int(value.size()) ? static_cast<unsigned char>(value[i]) : ' ';
        patch[nameStart + i] = c >= 32 && c < 127 ? uint8_t(c) : uint8_t(' ');
    }
}

Dump makeDump(const Patch& patch)
{
    Dump out{};
    std::copy(prefix.begin(), prefix.end(), out.begin());
    out[5] = 0x10;
    out[6] = 0x10;
    out[8] = 64;
    std::copy_n(patch.begin(), 256, out.begin() + 9);
    std::copy_n(patch.begin() + 256, 256, out.begin() + 266);
    out[265] = checksum(out.data() + 5, out.data() + 265);
    out[522] = checksum(out.data() + 5, out.data() + 522);
    out.back() = 0xf7;
    return out;
}

std::optional<Patch> readDump(const uint8_t* data, size_t size)
{
    if (size != Dump{}.size() || !singleHeader(data, size) || data[size - 1] != 0xf7 ||
        std::any_of(data + 5, data + size - 1, [](uint8_t v) { return v > 127; }) ||
        data[265] != checksum(data + 5, data + 265) ||
        data[522] != checksum(data + 5, data + 522)) return {};
    Patch patch{};
    std::copy_n(data + 9, 256, patch.begin());
    std::copy_n(data + 266, 256, patch.begin() + 256);
    return patch;
}

std::optional<Patch> currentSingle(const std::vector<uint8_t>& state)
{
    for (auto begin = state.begin(); begin != state.end();)
    {
        begin = std::find(begin, state.end(), uint8_t(0xf0));
        if (begin == state.end()) break;
        const auto end = std::find(begin, state.end(), uint8_t(0xf7));
        if (end == state.end()) break;
        if (end - begin >= 9 && begin[7] == 0 && begin[8] == 64)
            if (auto patch = readDump(&*begin, size_t(end - begin + 1))) return patch;
        begin = end + 1;
    }
    return {};
}

std::optional<Patch> parseFile(const std::vector<uint8_t>& bytes)
{
    if (bytes.empty() || bytes.size() > maxFileSize) return {};
    std::optional<Patch> patch;
    const auto accept = [&patch](const uint8_t* data, size_t size)
    {
        if (!singleHeader(data, size)) return true;
        if (patch) return false;
        patch = readDump(data, size);
        return patch.has_value();
    };
    if (bytes.size() >= 4 && std::equal(bytes.begin(), bytes.begin() + 4, "MThd"))
    {
        const auto be32 = [&bytes](size_t offset)
        {
            return (uint32_t(bytes[offset]) << 24) | (uint32_t(bytes[offset + 1]) << 16) |
                   (uint32_t(bytes[offset + 2]) << 8) | bytes[offset + 3];
        };
        if (bytes.size() < 14 || be32(4) < 6 || be32(4) > bytes.size() - 8) return {};
        const unsigned trackCount = unsigned(bytes[10]) * 256 + bytes[11];
        unsigned tracksSeen = 0;
        for (size_t offset = 8 + be32(4); offset < bytes.size();)
        {
            if (bytes.size() - offset < 8 || be32(offset + 4) > bytes.size() - offset - 8) return {};
            if (be32(offset) == 0x4d54726b) ++tracksSeen;
            offset += 8 + be32(offset + 4);
        }
        if (!trackCount || trackCount != tracksSeen) return {};
        std::vector<synthLib::midi::Event> events;
        std::string error;
        if (!synthLib::midi::readSmf(bytes, events, error)) return {};
        std::array<std::vector<uint8_t>, 256> pending;
        for (const auto& event : events)
        {
            auto& data = pending[event.port];
            const auto& part = event.bytes;
            if (part.empty()) continue;
            if (part.front() == 0xf0)
            {
                if (!data.empty()) return {};
                data = part;
            }
            else if (!data.empty() && (part.front() < 0x80 || part.front() == 0xf7))
                data.insert(data.end(), part.begin(), part.end());
            if (!data.empty() && data.back() == 0xf7)
            {
                if (!accept(data.data(), data.size())) return {};
                data.clear();
            }
        }
        if (std::any_of(pending.begin(), pending.end(), [](const auto& v) { return !v.empty(); })) return {};
    }
    else
    {
        for (auto begin = bytes.begin(); begin != bytes.end();)
        {
            if (*begin != 0xf0) return {};
            const auto end = std::find(begin, bytes.end(), uint8_t(0xf7));
            if (end == bytes.end() || !accept(&*begin, size_t(end - begin + 1))) return {};
            begin = end + 1;
        }
    }
    return patch;
}

std::vector<uint8_t> makeMidi(const Dump& dump)
{
    std::vector<uint8_t> bytes{
        'M','T','h','d',0,0,0,6,0,0,0,1,0,96,
        'M','T','r','k',0,0,2,0x13,0,0xf0,0x84,0x0b
    };
    bytes.reserve(bytes.size() + dump.size() + 4);
    bytes.insert(bytes.end(), dump.begin() + 1, dump.end());
    bytes.insert(bytes.end(), {0, 0xff, 0x2f, 0});
    return bytes;
}

std::optional<Patch> readFile(const fs::path& path)
{
    std::error_code error;
    if (fs::is_symlink(path, error)) return {};
    const auto size = fs::file_size(path, error);
    if (error || size == 0 || size > maxFileSize) return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) ||
        file.peek() != std::char_traits<char>::eof()) return {};
    return parseFile(bytes);
}

std::vector<fs::path> importFiles(const fs::path& folder)
{
    std::error_code error;
    std::vector<fs::path> files;
    fs::directory_iterator item(folder, fs::directory_options::skip_permission_denied, error), end;
    for (; item != end && files.size() < 512; item.increment(error))
    {
        const auto path = item->path();
        const auto ext = extension(path);
        if ((ext == ".syx" || ext == ".mid") && item->is_regular_file(error) &&
            !item->is_symlink(error) && path.filename().string().front() != '.') files.push_back(path);
    }
    std::sort(files.begin(), files.end());
    return files;
}

fs::path transferFolder(const fs::path& root, const char* folder)
{
    std::vector<fs::path> removable;
    std::ifstream mounts("/proc/mounts");
    for (std::string line; std::getline(mounts, line);)
    {
        std::istringstream fields(line);
        std::string device, path, type;
        if (!(fields >> device >> path >> type) ||
            (path.rfind("/media/", 0) != 0 && path.rfind("/run/media/", 0) != 0) || type == "tmpfs") continue;
        for (size_t i = 0; (i = path.find('\\', i)) != std::string::npos; ++i)
        {
            const auto octal = path.substr(i + 1, 3);
            if (octal.size() == 3 && octal.find_first_not_of("01234567") == std::string::npos)
                path.replace(i, 4, 1, char(std::stoi(octal, nullptr, 8)));
        }
        const auto leaf = fs::path(path).filename().string();
        if (leaf.rfind("az01-internal", 0) && leaf.rfind("acvs-", 0) && leaf.rfind("nvme", 0))
            removable.emplace_back(path);
    }
    std::sort(removable.begin(), removable.end());
    for (const auto& drive : removable)
        if (auto found = searchRoot(drive, folder); !found.empty()) return found;
    if (!root.empty() && root != root.root_path())
        if (auto found = searchRoot(root, folder); !found.empty()) return found;
    for (const auto* drive : {"/nvme", "/storage"})
        if (auto found = searchRoot(drive, folder); !found.empty()) return found;
    return {};
}

fs::path userSlot(const fs::path& root, int bank, int slot)
{
    if (bank < 1 || bank > userBanks || slot < 0 || slot >= programs) return {};
    return root / "OsTirusData" / (std::string("USER ") + char('A' + bank - 1)) /
           (std::to_string(slot + 1) + ".syx");
}

bool writeFile(const fs::path& path, const uint8_t* data, size_t size)
{
    if (path.empty()) return false;
    static std::atomic<unsigned> sequence{0};
    auto temp = path;
    temp += ".tmp-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) +
            "-" + std::to_string(sequence.fetch_add(1));
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(data), size);
    file.close();
    std::error_code error;
    bool written = bool(file);
    if (written)
    {
#if defined(_WIN32)
        written = MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        fs::rename(temp, path, error);
        written = !error;
#endif
    }
    if (!written) fs::remove(temp, error);
    return written;
}

bool writePatchPair(const fs::path& folder, int slot, const Patch& patch)
{
    if (folder.empty()) return false;
    auto label = name(patch);
    for (auto& c : label) if (std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos) c = '_';
    const auto stem = std::to_string(slot + 1) + " " + (label.empty() ? "Untitled" : label);
    const auto dump = makeDump(patch);
    const auto midi = makeMidi(dump);
    return writeFile(folder / (stem + ".syx"), dump.data(), dump.size()) &&
           writeFile(folder / (stem + ".mid"), midi.data(), midi.size());
}
}
