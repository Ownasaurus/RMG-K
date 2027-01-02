/*
 * Rosalie's Mupen GUI - https://github.com/Rosalie241/RMG
 *  Copyright (C) 2020-2025 Rosalie Wanders <rosalie@mailbox.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 3.
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
#include "MacFrameDeadline.hpp"
#include "Callback.hpp"
#include "Library.hpp"

#include "m64p/Api.hpp"

#include <AudioToolbox/AudioWorkInterval.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <os/workgroup.h>
#include <pthread.h>

#include <cstdint>
#include <cstdlib>
#include <string>

//
// Local Defines
//

// How long the work between two waits may take. macOS uses all of the time it
// is given, so this is what a frame takes, not a limit: with 10 ms the swap
// alone took 4 to 6 ms, and 3 ms was hardly faster than 6.
#define WORK_DEADLINE_NS 6000000ULL

// For the real-time policy, without which the work interval has less effect.
// A thread that computes for much longer than it said loses the policy.
#define FRAME_PERIOD_NS      16666667ULL
#define FRAME_COMPUTATION_NS 8000000ULL
#define FRAME_CONSTRAINT_NS  16000000ULL

//
// Local Variables
//

static thread_local os_workgroup_interval_t l_Interval = nullptr;
static thread_local os_workgroup_join_token_s l_JoinToken;
static thread_local bool l_Working = false;

//
// Local Functions
//

static uint64_t ns_to_ticks(uint64_t ns)
{
    static const mach_timebase_info_data_t timebase = []
    {
        mach_timebase_info_data_t info = {};
        mach_timebase_info(&info);
        return info;
    }();
    return ns * timebase.denom / timebase.numer;
}

static void set_core_wait_callback(void (*callback)(int))
{
    const auto setCallback = reinterpret_cast<void (*)(void (*)(int))>(
        CoreGetLibrarySymbol(static_cast<CoreLibraryHandle>(m64p::Core.GetHandle()), "set_frame_wait_callback"));
    if (setCallback != nullptr)
    {
        setCallback(callback);
    }
}

static void core_wait_callback(int waiting)
{
    CoreMacFrameDeadlineSetWaiting(waiting != 0);
}

//
// Exported Functions
//

CORE_EXPORT void CoreMacFrameDeadlineStart(void)
{
    const char* value = std::getenv("RMGK_WORK_INTERVAL");
    if (l_Interval != nullptr || (value != nullptr && value[0] == '0'))
    {
        return;
    }

    thread_time_constraint_policy_data_t policy = {};
    policy.period      = static_cast<uint32_t>(ns_to_ticks(FRAME_PERIOD_NS));
    policy.computation = static_cast<uint32_t>(ns_to_ticks(FRAME_COMPUTATION_NS));
    policy.constraint  = static_cast<uint32_t>(ns_to_ticks(FRAME_CONSTRAINT_NS));
    policy.preemptible = 1;
    const kern_return_t policyRet = thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
        reinterpret_cast<thread_policy_t>(&policy), THREAD_TIME_CONSTRAINT_POLICY_COUNT);

    // meant for audio, but it's the only public way to make one
    os_workgroup_interval_t interval = AudioWorkIntervalCreate("RMG-K frame", OS_CLOCK_MACH_ABSOLUTE_TIME, nullptr);
    const int joinRet = interval != nullptr ? os_workgroup_join(interval, &l_JoinToken) : -1;
    if (joinRet != 0)
    {
        if (interval != nullptr)
        {
            os_release(interval);
        }
        CoreAddCallbackMessage(CoreDebugMessageType::Warning,
            "Couldn't start a work interval (" + std::to_string(joinRet) + "), games may run on slower cores");
        return;
    }

    l_Interval = interval;
    set_core_wait_callback(core_wait_callback);
    CoreMacFrameDeadlineSetWaiting(false);
    CoreAddCallbackMessage(CoreDebugMessageType::Info,
        "Started a work interval (real-time policy: " + std::to_string(policyRet) + ")");
}

CORE_EXPORT void CoreMacFrameDeadlineStop(void)
{
    if (l_Interval == nullptr)
    {
        return;
    }

    set_core_wait_callback(nullptr);
    CoreMacFrameDeadlineSetWaiting(true);
    os_workgroup_leave(l_Interval, &l_JoinToken);
    os_release(l_Interval);
    l_Interval = nullptr;
}

CORE_EXPORT void CoreMacFrameDeadlineSetWaiting(bool waiting)
{
    if (l_Interval == nullptr || waiting != l_Working)
    {
        return;
    }

    if (waiting)
    {
        (void)os_workgroup_interval_finish(l_Interval, nullptr);
        l_Working = false;
    }
    else
    {
        const uint64_t now = mach_absolute_time();
        l_Working = os_workgroup_interval_start(l_Interval, now, now + ns_to_ticks(WORK_DEADLINE_NS), nullptr) == 0;
    }
}
