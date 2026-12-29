/*
 * Rosalie's Mupen GUI - https://github.com/Rosalie241/RMG
 *  Copyright (C) 2020-2025 Rosalie Wanders <rosalie@mailbox.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3.
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
#ifndef CORE_LIBRARYEXTENSION_HPP
#define CORE_LIBRARYEXTENSION_HPP

// The file extension of the core and of every plugin on this system
// (SO_EXT in Source/3rdParty/CMakeLists.txt).
#if defined(_WIN32)
#define CORE_LIBRARY_EXT_STR ".dll"
#elif defined(__APPLE__)
#define CORE_LIBRARY_EXT_STR ".dylib"
#else
#define CORE_LIBRARY_EXT_STR ".so"
#endif

#endif // CORE_LIBRARYEXTENSION_HPP
