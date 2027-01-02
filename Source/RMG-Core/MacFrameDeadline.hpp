/*
 * Rosalie's Mupen GUI - https://github.com/Rosalie241/RMG
 *  Copyright (C) 2020-2025 Rosalie Wanders <rosalie@mailbox.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3.
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
#ifndef CORE_MACFRAMEDEADLINE_HPP
#define CORE_MACFRAMEDEADLINE_HPP

#ifdef __APPLE__

// Tells macOS that the calling thread has work with a deadline every frame.
//
// A frame of an N64 game is a short burst of work and a long wait, which macOS
// takes for a light load: it runs it on the efficiency cores or at a low clock,
// whatever the thread's quality of service. With a work interval it sees when
// the work starts, when it should be done and when it was, and picks the core
// and the clock for that.
//
// RMGK_WORK_INTERVAL=0 turns it off, to compare.

// starts it for the calling thread, which has to stop it before it ends
void CoreMacFrameDeadlineStart(void);

// stops it for the calling thread
void CoreMacFrameDeadlineStop(void);

// the calling thread is about to wait (true), or has waited (false),
// does nothing on a thread that hasn't started it
void CoreMacFrameDeadlineSetWaiting(bool waiting);

#endif // __APPLE__

#endif // CORE_MACFRAMEDEADLINE_HPP
