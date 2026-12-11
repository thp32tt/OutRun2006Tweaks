#pragma once

namespace OutRunVR
{
    // A thread may be stopped between detour entry and the call to the original.
    // Disable only as a best effort. Never reset/move a published trampoline:
    // even a failed disable must leave a callable original for the closed gate.
    template<class Hook>
    void RetirePublishedHook(Hook& hook) noexcept
    {
        try
        {
            if (hook && hook.enabled())
                (void)hook.disable();
        }
        catch (...) {} // Native forwarding remains installed and callable.
    }
}
