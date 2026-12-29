/*
 * Rosalie's Mupen GUI - https://github.com/Rosalie241/RMG
 *  Copyright (C) 2020-2025 Rosalie Wanders <rosalie@mailbox.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3.
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
#ifndef UTILITIES_MACVULKAN_HPP
#define UTILITIES_MACVULKAN_HPP

namespace Utilities
{
#ifdef __APPLE__
// macOS has no Vulkan of its own: MoltenVK provides it on top of Metal. Points
// Qt and paraLLEl-RDP at the copy inside the app bundle, or else Homebrew's,
// unless the user chose a library with QT_VULKAN_LIB or GRANITE_VULKAN_LIBRARY.
// Has to be called before anything uses Vulkan.
void SelectMacVulkanLibrary(void);
#endif // __APPLE__
} // namespace Utilities

#endif // UTILITIES_MACVULKAN_HPP
