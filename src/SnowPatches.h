#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace snow
{
using Patch = std::array<uint8_t, 512>;
using Dump = std::array<uint8_t, 524>;
namespace fs = std::filesystem;

inline constexpr int nameStart = 240;
inline constexpr int nameLength = 10;
inline constexpr int category1 = 251;
inline constexpr int category2 = 252;
inline constexpr int programs = 128;
inline constexpr int factoryBanks = 50;
inline constexpr int userBanks = 4;
inline constexpr int presetKeys = (factoryBanks + userBanks) * programs;

const char* categoryName(int index);
std::string name(const Patch& patch);
void setName(Patch& patch, const std::string& value);
Dump makeDump(const Patch& patch);
std::optional<Patch> readDump(const uint8_t* data, size_t size);
std::optional<Patch> currentSingle(const std::vector<uint8_t>& state);
std::optional<Patch> parseFile(const std::vector<uint8_t>& bytes);
std::vector<uint8_t> makeMidi(const Dump& dump);
std::optional<Patch> readFile(const fs::path& path);
std::vector<fs::path> importFiles(const fs::path& folder);
fs::path transferFolder(const fs::path& root, const char* name);
fs::path userSlot(const fs::path& root, int bank, int slot);
bool writeFile(const fs::path& path, const uint8_t* data, size_t size);
bool writePatchPair(const fs::path& folder, int slot, const Patch& patch);
}
