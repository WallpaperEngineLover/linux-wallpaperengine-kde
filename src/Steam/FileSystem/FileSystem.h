#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Steam::FileSystem {
std::filesystem::path workshopDirectory (int appID, const std::string& contentID);
// every <library>/steamapps/workshop/content/<appID> that exists, in the order the libraries are found; empty when
// there is no Steam (never throws)
std::vector<std::filesystem::path> workshopContentDirectories (int appID);
std::filesystem::path appDirectory (const std::string& appDirectory, const std::string& path);
}