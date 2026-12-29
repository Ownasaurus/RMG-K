/*
 * Rosalie's Mupen GUI - https://github.com/Rosalie241/RMG
 *  Copyright (C) 2020-2025 Rosalie Wanders <rosalie@mailbox.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3.
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
#include "MacVulkan.hpp"

#ifdef __APPLE__

#include <climits>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#include <mach-o/dyld.h>

static std::filesystem::path get_exe_directory(void)
{
    char buffer[PATH_MAX] = {0};
    uint32_t bufferSize = sizeof(buffer);
    std::error_code error;
    if (_NSGetExecutablePath(buffer, &bufferSize) != 0)
    {
        return {};
    }
    return std::filesystem::canonical(buffer, error).parent_path();
}

void Utilities::SelectMacVulkanLibrary(void)
{
    if (std::getenv("QT_VULKAN_LIB") != nullptr || std::getenv("GRANITE_VULKAN_LIBRARY") != nullptr)
    {
        return;
    }

    const std::filesystem::path libraries[] = {
        get_exe_directory() / "../Frameworks/libMoltenVK.dylib",
        "/opt/homebrew/lib/libMoltenVK.dylib",
        "/usr/local/lib/libMoltenVK.dylib",
    };
    for (const std::filesystem::path& library : libraries)
    {
        std::error_code error;
        const std::filesystem::path path = std::filesystem::canonical(library, error);
        if (!error)
        {
            setenv("QT_VULKAN_LIB", path.c_str(), 1);
            setenv("GRANITE_VULKAN_LIBRARY", path.c_str(), 1);
            return;
        }
    }
}

#endif // __APPLE__
