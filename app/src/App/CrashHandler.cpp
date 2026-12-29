// SPDX-License-Identifier: MPL-2.0
//
// Everything between the crash and the record runs in the crashed process, on the
// crashed thread. The heap may be corrupt and any lock may be held by a thread
// that will never run again, so that path allocates nothing, takes no lock,
// formats and logs nothing, and calls only the kernel (WriteFile on a handle
// opened beforehand, VirtualQuery, the clock) and the unwinder that Windows has
// just used itself to find this handler.
#include "CrashHandler.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <csignal>

#include "CrashRecord.h"
#include "Log.h"
#include "Strings.h"

namespace urnw {
namespace {

// Prepared by InstallCrashHandler and only read after it.
HANDLE g_record = INVALID_HANDLE_VALUE;
char g_exeName[crash::kMaxNameBytes];
std::size_t g_exeNameSize = 0;
const void* g_exeImage = nullptr;
LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;

std::atomic<bool> g_armed{false};

// The crash's working memory: not on the stack, which may be what ran out.
CONTEXT g_context;
crash::FixedText<512> g_text;
char g_name[crash::kMaxNameBytes];

void WriteText() {
  DWORD written = 0;
  ::WriteFile(g_record, g_text.Data(), static_cast<DWORD>(g_text.Size()), &written, nullptr);
  g_text.Clear();
}

// One frame, by the binary its address lies in. An address in no binary, as code
// made at run time has, is left out.
void WriteFrame(std::uint64_t address) {
  MEMORY_BASIC_INFORMATION memory{};
  if (::VirtualQuery(reinterpret_cast<const void*>(address), &memory, sizeof(memory)) == 0) return;
  if (memory.Type != MEM_IMAGE || memory.AllocationBase == nullptr) return;
  const std::uint64_t offset = address - reinterpret_cast<std::uint64_t>(memory.AllocationBase);
  if (memory.AllocationBase == g_exeImage) {
    crash::AppendFrame(g_text, g_exeName, g_exeNameSize, offset);
  } else {
    const std::size_t size =
        crash::ExportedName(static_cast<const unsigned char*>(memory.AllocationBase), g_name);
    if (size == 0) return;
    crash::AppendFrame(g_text, g_name, size, offset);
  }
  WriteText();
}

// Up the crashed thread's stack from g_context, which it consumes.
void WriteFrames() {
  for (int i = 0; i < crash::kMaxFrames; ++i) {
#if defined(_M_X64)
    const DWORD64 address = g_context.Rip;
#elif defined(_M_ARM64)
    const DWORD64 address = g_context.Pc;
#else
#error "CrashHandler.cpp walks x64 and ARM64 stacks"
#endif
    if (address == 0) return;
    WriteFrame(address);
    DWORD64 image = 0;
    const PRUNTIME_FUNCTION function = ::RtlLookupFunctionEntry(address, &image, nullptr);
    if (function != nullptr) {
      void* handlerData = nullptr;
      DWORD64 establisher = 0;
      ::RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, address, function, &g_context, &handlerData,
                         &establisher, nullptr);
      continue;
    }
    // a function with no unwind data calls nothing and moves no stack: its
    // return address is where the call left it
#if defined(_M_X64)
    g_context.Rip = *reinterpret_cast<const DWORD64*>(g_context.Rsp);
    g_context.Rsp += sizeof(DWORD64);
#else
    if (g_context.Pc == g_context.Lr) return;
    g_context.Pc = g_context.Lr;
#endif
  }
}

// The record, once: of two threads that crash together, and of one crash that
// reaches two of the handlers below, the first writes.
void Record(std::uint32_t code, const CONTEXT& context) {
  if (!g_armed.exchange(false, std::memory_order_acq_rel)) return;
  FILETIME now{};
  ::GetSystemTimeAsFileTime(&now);
  g_text.Clear();
  // first, and by itself: a stack too broken to walk still leaves the crash
  crash::AppendHead(g_text, crash::UnixMillis(now.dwHighDateTime, now.dwLowDateTime), code);
  WriteText();
  g_context = context;
  __try {
    WriteFrames();
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    // the frames so far are kept
  }
}

LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* pointers) {
  if (pointers != nullptr && pointers->ExceptionRecord != nullptr &&
      pointers->ContextRecord != nullptr) {
    Record(pointers->ExceptionRecord->ExceptionCode, *pointers->ContextRecord);
  }
  // The C runtime's own filter, which ends an unhandled C++ exception in
  // abort(), and then Windows' error reporting: both as before.
  return g_previousFilter != nullptr ? g_previousFilter(pointers) : EXCEPTION_CONTINUE_SEARCH;
}

void OnAbort(int) {
  // returns into abort(), which ends the process
  RecordCrash(crash::kAbortCode);
}

}  // namespace

void InstallCrashHandler(const std::filesystem::path& logDir) {
  if (g_record != INVALID_HANDLE_VALUE) return;

  g_exeImage = ::GetModuleHandleW(nullptr);
  wchar_t path[MAX_PATH]{};
  const DWORD size = ::GetModuleFileNameW(nullptr, path, MAX_PATH);
  const std::string name = Narrow(std::filesystem::path(path, path + size).filename().wstring());
  g_exeNameSize = name.copy(g_exeName, crash::kMaxNameBytes);

  // Opened now, because a crashed process cannot build a path safely. Shared for
  // reading and deleting, so the next start can take it whatever became of this
  // process. A run that never crashes leaves it empty, which the sdk reads as no
  // crash.
  const std::filesystem::path file = logDir / crash::kPendingFileName;
  g_record = ::CreateFileW(file.c_str(), GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (g_record == INVALID_HANDLE_VALUE) {
    LogWarn("crash handler: the record file did not open ({}), so a crash of this run is not kept",
            ::GetLastError());
    return;
  }

  // room for the handler on the UI thread's stack when that stack ran out
  ULONG guaranteed = 32 * 1024;
  ::SetThreadStackGuarantee(&guaranteed);
  g_armed.store(true, std::memory_order_release);
  g_previousFilter = ::SetUnhandledExceptionFilter(&OnUnhandledException);
  // std::set_terminate holds for one thread; the signal is the process's
  std::signal(SIGABRT, &OnAbort);
}

void RecordCrash(std::uint32_t code) {
  // g_context is the first writer's alone, so this capture has its own
  CONTEXT here{};
  ::RtlCaptureContext(&here);
  Record(code, here);
}

void DisarmCrashHandler() { g_armed.store(false, std::memory_order_release); }

}  // namespace urnw
