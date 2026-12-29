/* Ob handles and Nt synchronisation objects. Xbox handles for events, semaphores, mutants
 * and threads are host Windows handles. Object names are logged but not shared yet. */
#include <intrin.h>

#include "audio/adx_lock.h"
#include "kernel.h"
#include "xboxkrnl_impl.h"

static void note_name(const char *what, PXOBJECT_ATTRIBUTES oa)
{
    if (oa && oa->ObjectName && oa->ObjectName->Buffer)
        KTRACE("%s: named object '%.*s' created unnamed\n", what, oa->ObjectName->Length, oa->ObjectName->Buffer);
}

NTSTATUS XBAPI xbox_NtClose(HANDLE Handle)
{
    adx_stress_close();
    io_forget_handle(Handle);
    return CloseHandle(Handle) ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

NTSTATUS XBAPI xbox_NtDuplicateObject(HANDLE SourceHandle, PHANDLE TargetHandle, DWORD Options)
{
    HANDLE p = GetCurrentProcess();
    return DuplicateHandle(p, SourceHandle, p, TargetHandle, 0, FALSE, Options | DUPLICATE_SAME_ACCESS)
               ? STATUS_SUCCESS : nt_last_error_status();
}

NTSTATUS XBAPI xbox_NtCreateEvent(PHANDLE EventHandle, PXOBJECT_ATTRIBUTES ObjectAttributes, ULONG EventType,
                                  BOOLEAN InitialState)
{
    /* EventType: 0 = NotificationEvent (manual reset), 1 = SynchronizationEvent (auto reset). */
    note_name("NtCreateEvent", ObjectAttributes);
    *EventHandle = CreateEventW(NULL, EventType == 0, InitialState != 0, NULL);
    return *EventHandle ? STATUS_SUCCESS : nt_last_error_status();
}

NTSTATUS XBAPI xbox_NtSetEvent(HANDLE EventHandle, PLONG PreviousState)
{
    if (PreviousState)
        *PreviousState = WaitForSingleObject(EventHandle, 0) == WAIT_OBJECT_0; /* approximate */
    return SetEvent(EventHandle) ? STATUS_SUCCESS : nt_last_error_status();
}

NTSTATUS XBAPI xbox_NtClearEvent(HANDLE EventHandle)
{
    return ResetEvent(EventHandle) ? STATUS_SUCCESS : nt_last_error_status();
}

NTSTATUS XBAPI xbox_NtPulseEvent(HANDLE EventHandle, PLONG PreviousState)
{
    if (PreviousState)
        *PreviousState = 0;
    return PulseEvent(EventHandle) ? STATUS_SUCCESS : nt_last_error_status();
}

NTSTATUS XBAPI xbox_NtCreateSemaphore(PHANDLE SemaphoreHandle, PXOBJECT_ATTRIBUTES ObjectAttributes,
                                      LONG InitialCount, LONG MaximumCount)
{
    note_name("NtCreateSemaphore", ObjectAttributes);
    *SemaphoreHandle = CreateSemaphoreW(NULL, InitialCount, MaximumCount, NULL);
    return *SemaphoreHandle ? STATUS_SUCCESS : nt_last_error_status();
}

NTSTATUS XBAPI xbox_NtReleaseSemaphore(HANDLE SemaphoreHandle, LONG ReleaseCount, PLONG PreviousCount)
{
    return ReleaseSemaphore(SemaphoreHandle, ReleaseCount, PreviousCount) ? STATUS_SUCCESS
                                                                           : nt_last_error_status();
}

NTSTATUS XBAPI xbox_NtCreateMutant(PHANDLE MutantHandle, PXOBJECT_ATTRIBUTES ObjectAttributes, BOOLEAN InitialOwner)
{
    note_name("NtCreateMutant", ObjectAttributes);
    *MutantHandle = CreateMutexW(NULL, InitialOwner != 0, NULL);
    return *MutantHandle ? STATUS_SUCCESS : nt_last_error_status();
}

NTSTATUS XBAPI xbox_NtReleaseMutant(HANDLE MutantHandle, PLONG PreviousCount)
{
    if (PreviousCount)
        *PreviousCount = 0;
    return ReleaseMutex(MutantHandle) ? STATUS_SUCCESS : nt_last_error_status();
}

/* Every wait releases CRI ADX's lock if the thread holds it, as the Xbox's priority lock did
 * (audio/adx_lock.c); a zero timeout only polls. */
#define ADX_WAIT(ms, call)                                         do {                                                               DWORD ms_ = (ms);                                              int held_ = ms_ ? adx_wait_begin() : 0;                        DWORD r_ = (call);                                             adx_wait_end(held_);                                           result = r_;                                               } while (0)

NTSTATUS XBAPI xbox_NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    DWORD result;
    ADX_WAIT(nt_timeout_ms(Timeout), WaitForSingleObjectEx(Handle, ms_, Alertable));
    return nt_wait_status(result, 1);
}

NTSTATUS XBAPI xbox_NtWaitForSingleObjectEx(HANDLE Handle, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                            PLARGE_INTEGER Timeout)
{
    DWORD result;
    (void)WaitMode;
    ADX_WAIT(nt_timeout_ms(Timeout), WaitForSingleObjectEx(Handle, ms_, Alertable));
    return nt_wait_status(result, 1);
}

NTSTATUS XBAPI xbox_NtWaitForMultipleObjectsEx(ULONG Count, HANDLE *Handles, ULONG WaitType,
                                               KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                               PLARGE_INTEGER Timeout)
{
    DWORD result;
    (void)WaitMode;
    /* WaitType: 0 = WaitAll, 1 = WaitAny. */
    ADX_WAIT(nt_timeout_ms(Timeout), WaitForMultipleObjectsEx(Count, Handles, WaitType == 0, ms_, Alertable));
    return nt_wait_status(result, Count);
}

NTSTATUS XBAPI xbox_NtSignalAndWaitForSingleObjectEx(HANDLE SignalHandle, HANDLE WaitHandle,
                                                     KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                                     PLARGE_INTEGER Timeout)
{
    DWORD result;
    (void)WaitMode;
    ADX_WAIT(nt_timeout_ms(Timeout), SignalObjectAndWait(SignalHandle, WaitHandle, ms_, Alertable));
    return nt_wait_status(result, 1);
}

NTSTATUS XBAPI xbox_NtYieldExecution(void)
{
    SwitchToThread();
    return STATUS_SUCCESS;
}

NTSTATUS XBAPI xbox_KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    DWORD result, ms = nt_timeout_ms(Interval);
    (void)WaitMode;
    if (!ms && !adx_in_turn()) {
        /* CRI ADX's stop waits for a read with Sleep(0) (0x141010), and the read ends in the vblank thread's turn,
         * which on the Xbox outranks the game's thread and needs no invitation: let it have the lock. */
        int held = adx_wait_begin();
        result = SleepEx(held ? 1 : 0, Alertable);
        adx_wait_end(held);
    } else {
        ADX_WAIT(ms, SleepEx(ms_, Alertable));
    }
    return result == WAIT_IO_COMPLETION ? (NTSTATUS)0x000000C0L : STATUS_SUCCESS;
}

NTSTATUS XBAPI xbox_NtResumeThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount)
{
    DWORD r = ResumeThread(ThreadHandle);
    if (r == (DWORD)-1)
        return nt_last_error_status();
    if (PreviousSuspendCount)
        *PreviousSuspendCount = r;
    return STATUS_SUCCESS;
}

/* The threads that have suspended themselves (CRI ADX's worker), and where their stacks were when they last did. */
#define SELF_SUSPENDERS 16
static struct {
    volatile LONG thread;
    const void *volatile stack;
} g_self_suspended[SELF_SUSPENDERS];

static void note_self_suspend(DWORD thread, const void *stack)
{
    for (int i = 0; i < SELF_SUSPENDERS; i++) {
        LONG was = InterlockedCompareExchange(&g_self_suspended[i].thread, (LONG)thread, 0);
        if (!was || was == (LONG)thread) {
            g_self_suspended[i].stack = stack;
            return;
        }
    }
}

const void *self_suspend_stack(DWORD thread)
{
    for (int i = 0; i < SELF_SUSPENDERS; i++)
        if (g_self_suspended[i].thread == (LONG)thread)
            return g_self_suspended[i].stack;
    return NULL;
}

NTSTATUS XBAPI xbox_NtSuspendThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount)
{
    /* suspending itself is a wait too (CRI ADX's worker, 0x13BDBD) */
    int self = GetThreadId(ThreadHandle) == GetCurrentThreadId();
    int held = self ? adx_wait_begin() : 0;
    DWORD r;
    if (self)
        note_self_suspend(GetCurrentThreadId(), _AddressOfReturnAddress());
    r = SuspendThread(ThreadHandle);
    adx_wait_end(held);
    if (r == (DWORD)-1)
        return nt_last_error_status();
    if (PreviousSuspendCount)
        *PreviousSuspendCount = r;
    return STATUS_SUCCESS;
}
