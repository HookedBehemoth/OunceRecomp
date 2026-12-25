// os.h's calls of the operating system, each the C++ of host/host_*.h under its C name
#include "host/os.h"

#include <cstring>
#include <new>

#include "host/host_Clock.h"
#include "host/host_Fault.h"
#include "host/host_File.h"
#include "host/host_Memory.h"
#include "host/host_Module.h"
#include "host/host_Mutex.h"
#include "host/host_Process.h"
#include "host/host_Thread.h"

namespace {

/// A C struct that is the C++ object's memory: zeroed (or its _INIT), it is one
template <typename T, typename C>
T& As(C* pObject) {
    static_assert(sizeof(T) == sizeof(C) && alignof(T) == alignof(C));
    return *reinterpret_cast<T*>(pObject);
}
host::Mutex& ToHost(os_mutex* m) { return As<host::Mutex>(m); }
host::ReaderWriterLock& ToHost(os_rwlock* l) { return As<host::ReaderWriterLock>(l); }

/// An opaque handle: the C++ object itself
host::Thread* ToHost(os_thread* t) { return reinterpret_cast<host::Thread*>(t); }
host::Library* ToHost(os_lib* l) { return reinterpret_cast<host::Library*>(l); }
host::File* ToHost(os_file* f) { return reinterpret_cast<host::File*>(f); }

constexpr int ToC(host::Error error) { return static_cast<int>(error); }
int ToC(host::PathKind kind) {
    const int type = kind.type == host::PathKind::Type::Folder ? OS_PATH_DIR : kind.type == host::PathKind::Type::File ? OS_PATH_FILE : OS_PATH_NONE;
    return type | (kind.isLink ? OS_PATH_LINK : 0);
}

/// A result's object as a handle that the caller closes, and its error
template <typename C, typename T>
C* ToHandle(host::Result<T> result, int* pError) {
    if (pError) *pError = ToC(result.GetError());
    return result ? reinterpret_cast<C*>(new T(std::move(*result))) : nullptr;
}

static_assert(OS_EFAIL == ToC(host::Error::Failed) && OS_ENOENT == ToC(host::Error::NotFound) && OS_EEXIST == ToC(host::Error::Exists) &&
              OS_EACCES == ToC(host::Error::Access) && OS_ENOMEM == ToC(host::Error::NoMemory) && OS_ETIMEDOUT == ToC(host::Error::TimedOut) &&
              OS_ENOTEMPTY == ToC(host::Error::NotEmpty) && OS_EINVAL == ToC(host::Error::Invalid) && OS_ENOSPC == ToC(host::Error::NoSpace) &&
              OS_ELOSTLINK == ToC(host::Error::LostLink));
static_assert(OS_FOREVER == host::kForever && OS_PATH_MAX == host::kPathMax);
static_assert(OS_READ == static_cast<int>(host::OpenMode::Read) && OS_WRITE == static_cast<int>(host::OpenMode::Write) &&
              OS_CREATE == static_cast<int>(host::OpenMode::Create) && OS_EXCL == static_cast<int>(host::OpenMode::Exclusive) &&
              OS_TRUNC == static_cast<int>(host::OpenMode::Truncate));
static_assert(OS_PROT_RW == static_cast<int>(host::Protection::ReadWrite) && OS_PROT_X == static_cast<int>(host::Protection::Execute));
static_assert(OS_PRIO_IDLE == static_cast<int>(host::ThreadPriority::Idle) && OS_PRIO_HIGHEST == static_cast<int>(host::ThreadPriority::Highest));
static_assert(OS_FAULT_ACCESS == static_cast<int>(host::FaultKind::Access) && OS_FAULT_ABORT == static_cast<int>(host::FaultKind::Abort) &&
              OS_FAULT_RESUME == static_cast<int>(host::FaultAnswer::Resume));
static_assert(sizeof(os_mem_use) == sizeof(host::MemoryUse));

/// A C handler, which `data` is
host::FaultAnswer AskC(const host::Fault& fault, uintptr_t data) {
    const os_fault f{static_cast<int>(fault.kind), fault.isWrite, fault.address, fault.pc};
    return static_cast<host::FaultAnswer>(reinterpret_cast<os_fault_fn>(data)(&f));
}

}  // namespace

extern "C" {

// ---- time ----
int64_t os_now_ns(void) { return host::NowNs(); }
void os_sleep_ns(int64_t ns) { host::SleepNs(ns); }

// ---- locks ----
void os_mutex_lock(os_mutex* m) { ToHost(m).Lock(); }
void os_mutex_unlock(os_mutex* m) { ToHost(m).Unlock(); }
void os_rwlock_lock(os_rwlock* l) { ToHost(l).LockWrite(); }
void os_rwlock_unlock(os_rwlock* l) { ToHost(l).UnlockWrite(); }
void os_rwlock_lock_shared(os_rwlock* l) { ToHost(l).LockRead(); }
void os_rwlock_unlock_shared(os_rwlock* l) { ToHost(l).UnlockRead(); }
void os_once_run(os_once* o, void (*fn)(void* arg), void* arg) {
    As<host::Once>(o).Run([&] { fn(arg); });
}

// ---- threads ----
os_thread* os_thread_start(os_thread_fn fn, void* arg, size_t stack, const char* name) {
    return reinterpret_cast<os_thread*>(host::ThreadRef::Start(fn, arg, stack, name).Detach());
}
os_thread* os_thread_current(void) { return reinterpret_cast<os_thread*>(&host::Thread::Current()); }
void os_thread_release(os_thread* t) {
    if (t) ToHost(t)->Release();
}
uint32_t os_tid(void) { return host::CurrentThreadId(); }
void os_thread_name(os_thread* t, char* out, size_t cap) { ToHost(t)->CopyName(out, cap); }
bool os_thread_set_priority(os_thread* t, int prio) { return ToHost(t)->SetPriority(static_cast<host::ThreadPriority>(prio)); }
int os_thread_priority(os_thread* t) { return static_cast<int>(ToHost(t)->GetPriority()); }
void os_exit(int code) { host::ExitProcess(code); }

// ---- processors ----
int os_cpu_count(void) { return host::GetProcessorCount(); }

// ---- memory ----
size_t os_page_size(void) { return host::GetPageSize(); }
int os_mem_protect(void* addr, size_t size, int prot) { return ToC(host::ProtectMemory(addr, size, static_cast<host::Protection>(prot))); }
int os_mem_resident(const void* addr, size_t size, uint8_t* out) { return ToC(host::GetResidentPages(addr, size, out)); }
void os_mem_use_get(os_mem_use* out) {
    const host::MemoryUse use = host::GetMemoryUse();
    *out = {use.resident, use.privateBytes, use.fileBytes, use.sharedBytes};
}

// ---- faults ----
void os_fault_add(os_fault_fn fn, bool first) {
    host::AddFaultHandler(AskC, reinterpret_cast<uintptr_t>(fn), first ? host::FaultOrder::First : host::FaultOrder::Last);
}
bool os_fault_step(void (*done)(void* arg), void* arg) { return host::StepAfterFault(done, arg); }

// ---- modules ----
os_lib* os_lib_open(const char* path) { return reinterpret_cast<os_lib*>(host::Library::Open(path)); }
void* os_lib_sym(os_lib* l, const char* name) { return l ? ToHost(l)->FindSymbol(name) : nullptr; }
int os_exe_path(char* out, size_t cap) { return host::GetExecutablePath(out, cap); }
uintptr_t os_exe_base(void) { return host::GetExecutableBase(); }

// ---- files and folders ----
os_file* os_file_open(const char* path, int flags, int* err) {
    return ToHandle<os_file>(host::File::Open(path, static_cast<host::OpenMode>(flags)), err);
}
int64_t os_file_read_at(os_file* f, void* buf, size_t n, uint64_t at) { return ToHost(f)->ReadAt({static_cast<std::byte*>(buf), n}, at); }
int64_t os_file_write_at(os_file* f, const void* buf, size_t n, uint64_t at) {
    return ToHost(f)->WriteAt({static_cast<const std::byte*>(buf), n}, at);
}
int64_t os_file_size(os_file* f) { return ToHost(f)->GetSize(); }
int os_file_resize(os_file* f, uint64_t size) { return ToC(ToHost(f)->Resize(size)); }
void os_file_close(os_file* f) { delete ToHost(f); }
bool os_file_trylock(os_file* f) { return ToHost(f)->TryLock() != host::File::Lock::Held; }
void os_file_random(os_file* f) { ToHost(f)->ExpectRandomReads(); }
const void* os_file_map_read(os_file* f, size_t* size) {
    const std::span<const std::byte> bytes = ToHost(f)->MapForever();
    *size = bytes.size();
    return bytes.data();
}
int os_path_kind(const char* path) { return ToC(host::GetPathKind(path)); }
int os_mkdir(const char* path) { return ToC(host::MakeFolder(path)); }
int os_rename(const char* from, const char* to, bool replace) {
    return ToC(host::Rename(from, to, replace ? host::Replace::Yes : host::Replace::No));
}

// ---- the process ----
uint32_t hos_game_path_a(char* buf, uint32_t size) { return host::GetGamePath(buf, size); }

}  // extern "C"
