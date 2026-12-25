// os.h's calls of the operating system, each the C++ of host/host_*.h under its C name
#include "host/os.h"

#include <cstring>
#include <new>

#include "host/host_Clock.h"
#include "host/host_Fault.h"
#include "host/host_Fiber.h"
#include "host/host_File.h"
#include "host/host_Memory.h"
#include "host/host_Module.h"
#include "host/host_Mutex.h"
#include "host/host_PageWatch.h"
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
host::ConditionVariable& ToHost(os_cond* c) { return As<host::ConditionVariable>(c); }
host::Event& ToHost(os_event* e) { return As<host::Event>(e); }

/// An opaque handle: the C++ object itself
host::Thread* ToHost(os_thread* t) { return reinterpret_cast<host::Thread*>(t); }
host::Fiber* ToHost(os_fiber* f) { return reinterpret_cast<host::Fiber*>(f); }
host::Library* ToHost(os_lib* l) { return reinterpret_cast<host::Library*>(l); }
host::File* ToHost(os_file* f) { return reinterpret_cast<host::File*>(f); }
host::Folder* ToHost(os_dir* d) { return reinterpret_cast<host::Folder*>(d); }

constexpr int ToC(host::Error error) { return static_cast<int>(error); }
constexpr int WaitToC(bool isDone) { return isDone ? OS_OK : OS_ETIMEDOUT; }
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
static_assert(OS_CPU_READ == static_cast<int>(host::Protection::Read) && OS_CPU_READ_WRITE == static_cast<int>(host::Protection::ReadWrite));
static_assert(OS_PRIO_IDLE == static_cast<int>(host::ThreadPriority::Idle) && OS_PRIO_HIGHEST == static_cast<int>(host::ThreadPriority::Highest));
static_assert(OS_FAULT_ACCESS == static_cast<int>(host::FaultKind::Access) && OS_FAULT_ABORT == static_cast<int>(host::FaultKind::Abort) &&
              OS_FAULT_RESUME == static_cast<int>(host::FaultAnswer::Resume));
static_assert(sizeof(os_mem_use) == sizeof(host::MemoryUse) && sizeof(uint64_t[2]) == sizeof(host::PageRun));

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
void os_yield(void) { host::Yield(); }

// ---- locks ----
void os_mutex_lock(os_mutex* m) { ToHost(m).Lock(); }
void os_mutex_unlock(os_mutex* m) { ToHost(m).Unlock(); }
void os_rwlock_lock(os_rwlock* l) { ToHost(l).LockWrite(); }
void os_rwlock_unlock(os_rwlock* l) { ToHost(l).UnlockWrite(); }
void os_rwlock_lock_shared(os_rwlock* l) { ToHost(l).LockRead(); }
void os_rwlock_unlock_shared(os_rwlock* l) { ToHost(l).UnlockRead(); }
int os_cond_wait(os_cond* c, os_mutex* m, int64_t timeout_ns) { return WaitToC(ToHost(c).Wait(ToHost(m), timeout_ns)); }
void os_cond_signal(os_cond* c) { ToHost(c).Signal(); }
void os_cond_broadcast(os_cond* c) { ToHost(c).Broadcast(); }
void os_event_init(os_event* e, bool manual, bool set) {
    ToHost(e).Reinitialize(manual ? host::EventReset::Manual : host::EventReset::Auto, set);
}
void os_event_set(os_event* e) { ToHost(e).Set(); }
int os_event_wait(os_event* e, int64_t timeout_ns) { return WaitToC(ToHost(e).Wait(timeout_ns)); }
void os_once_run(os_once* o, void (*fn)(void* arg), void* arg) {
    As<host::Once>(o).Run([&] { fn(arg); });
}

// ---- threads ----
os_thread* os_thread_start(os_thread_fn fn, void* arg, size_t stack, const char* name) {
    return reinterpret_cast<os_thread*>(host::ThreadRef::Start(fn, arg, stack, name).Detach());
}
os_thread* os_thread_current(void) { return reinterpret_cast<os_thread*>(&host::Thread::Current()); }
void os_thread_retain(os_thread* t) { ToHost(t)->Retain(); }
void os_thread_release(os_thread* t) {
    if (t) ToHost(t)->Release();
}
int os_thread_join(os_thread* t, int64_t timeout_ns) { return WaitToC(ToHost(t)->Join(timeout_ns)); }
uint32_t os_thread_tid(os_thread* t) { return ToHost(t)->GetId(); }
uint32_t os_tid(void) { return host::CurrentThreadId(); }
int64_t os_self_cpu_ns(void) { return host::CurrentThreadCpuNs(); }
void os_thread_set_name(os_thread* t, const char* name) { ToHost(t)->SetName(name); }
void os_thread_name(os_thread* t, char* out, size_t cap) { ToHost(t)->CopyName(out, cap); }
bool os_thread_set_priority(os_thread* t, int prio) { return ToHost(t)->SetPriority(static_cast<host::ThreadPriority>(prio)); }
int os_thread_priority(os_thread* t) { return static_cast<int>(ToHost(t)->GetPriority()); }
uint64_t os_thread_set_affinity(os_thread* t, uint64_t mask) { return ToHost(t)->SetAffinity(mask); }
void os_thread_exit(void) { host::Thread::Exit(); }
void os_exit(int code) { host::ExitProcess(code); }
int os_threads_cpu(os_threads_cpu_fn fn, void* ctx) {
    struct Call {
        os_threads_cpu_fn fn;
        void* ctx;
    } call{fn, ctx};
    return host::VisitThreads(
        [](void* pContext, const host::ThreadUse& use) {
            const Call& c = *static_cast<const Call*>(pContext);
            c.fn(c.ctx, use.id, use.pName, use.cpuNs);
        },
        &call);
}

// ---- processors ----
int os_cpu_count(void) { return host::GetProcessorCount(); }
uint64_t os_process_affinity(void) { return host::GetProcessAffinity(); }
int os_cpu_cores(uint64_t* masks, int cap) { return host::GetCoreMasks(masks, cap); }

// ---- fibers ----
os_fiber* os_fiber_from_thread(void) { return reinterpret_cast<os_fiber*>(host::Fiber::FromThread()); }
os_fiber* os_fiber_create(size_t stack, os_fiber_fn fn, void* arg) {
    return reinterpret_cast<os_fiber*>(host::Fiber::Create(stack, fn, arg));
}
void os_fiber_switch(os_fiber* to) { ToHost(to)->Switch(); }
void os_fiber_delete(os_fiber* f) { host::Fiber::Destroy(ToHost(f)); }

// ---- memory ----
size_t os_page_size(void) { return host::GetPageSize(); }
int os_mem_protect(void* addr, size_t size, int prot) { return ToC(host::ProtectMemory(addr, size, static_cast<host::Protection>(prot))); }
int os_mem_resident(const void* addr, size_t size, uint8_t* out) { return ToC(host::GetResidentPages(addr, size, out)); }
void os_mem_use_get(os_mem_use* out) {
    const host::MemoryUse use = host::GetMemoryUse();
    *out = {use.resident, use.privateBytes, use.fileBytes, use.sharedBytes};
}
int os_mem_available(uint64_t* ram, uint64_t* swap) {
    host::Result<host::MachineMemory> memory = host::GetMachineMemory();
    if (!memory) return ToC(memory.GetError());
    *ram = memory->ram;
    *swap = memory->swap;
    return OS_OK;
}

// ---- mappings ----
static int ToC(host::Result<host::Mapping> result, os_cpu_mapping* mapping) {
    if (result) {
        const host::Mapping::Parts parts = result->Detach();
        *mapping = {parts.pData, parts.size, parts.pAllocation, parts.allocationSize};
    }
    return ToC(result.GetError());
}
static host::Mapping Adopt(const os_cpu_mapping* mapping) {
    return host::Mapping::Adopt({mapping->data, mapping->size, mapping->allocation, mapping->allocation_size});
}
int os_cpu_mapping_reserve(os_cpu_mapping* mapping, size_t size, size_t alignment) {
    return ToC(host::Mapping::Reserve(size, alignment), mapping);
}
int os_cpu_mapping_reserve_at(os_cpu_mapping* mapping, uint64_t addr, size_t size) {
    return ToC(host::Mapping::ReserveAt(addr, size), mapping);
}
int os_cpu_mapping_commit(os_cpu_mapping* mapping, size_t offset, size_t size) {
    host::Mapping adopted = Adopt(mapping);
    const host::Error error = adopted.Commit(offset, size);
    (void)adopted.Detach();
    return ToC(error);
}
void os_cpu_mapping_discard(void* p, size_t n) { host::DiscardPages(p, n); }
uint64_t os_cpu_mapping_resident(const os_cpu_mapping* mapping) {
    host::Mapping adopted = Adopt(mapping);
    const uint64_t size = adopted.GetResidentSize();
    (void)adopted.Detach();
    return size;
}
void os_cpu_mapping_release(os_cpu_mapping* mapping) {
    if (!mapping) return;
    (void)Adopt(mapping);   // (gone with it)
    *mapping = {};
}
int os_cpu_mapping_protect(void* p, size_t n, int access) { return ToC(host::ProtectPages(p, n, static_cast<host::Protection>(access))); }

int os_mem_watch(void* base, size_t size) { return ToC(host::WatchPages(base, size)); }
int os_mem_unwatch(void* base, size_t size) { return ToC(host::UnwatchPages(base, size)); }
long os_mem_written(void* base, size_t size, uint64_t (*runs)[2], size_t max) {
    return static_cast<long>(host::TakeWrittenPages(base, size, {reinterpret_cast<host::PageRun*>(runs), runs ? max : 0}));
}
int os_mem_watch_test_fallback(size_t budget) { return ToC(host::UseFallbackPageWatch(budget)); }

// ---- faults ----
void os_fault_add(os_fault_fn fn, bool first) {
    host::AddFaultHandler(AskC, reinterpret_cast<uintptr_t>(fn), first ? host::FaultOrder::First : host::FaultOrder::Last);
}
bool os_fault_step(void (*done)(void* arg), void* arg) { return host::StepAfterFault(done, arg); }

// ---- modules ----
os_lib* os_lib_open(const char* path) { return reinterpret_cast<os_lib*>(host::Library::Open(path)); }
void* os_lib_sym(os_lib* l, const char* name) { return l ? ToHost(l)->FindSymbol(name) : nullptr; }
int os_exe_path(char* out, size_t cap) { return host::GetExecutablePath(out, cap); }
uintptr_t os_module_of(const void* addr, char* out, size_t cap) { return host::FindModule(addr, out, cap); }
uintptr_t os_exe_base(void) { return host::GetExecutableBase(); }
int os_backtrace(void** pcs, int cap) { return host::CaptureBacktrace(pcs, cap); }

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
int os_file_flush(os_file* f) { return ToC(ToHost(f)->Flush()); }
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
int os_rmdir(const char* path) { return ToC(host::RemoveFolder(path)); }
int os_remove(const char* path) { return ToC(host::RemoveFile(path)); }
int os_rename(const char* from, const char* to, bool replace) {
    return ToC(host::Rename(from, to, replace ? host::Replace::Yes : host::Replace::No));
}
int os_chdir(const char* path) { return ToC(host::ChangeFolder(path)); }
os_dir* os_dir_open(const char* path, int* err) { return ToHandle<os_dir>(host::Folder::Open(path), err); }
bool os_dir_next(os_dir* d, os_dirent* e) {
    host::FolderEntry entry;
    if (!ToHost(d)->Next(&entry)) return false;
    static_assert(sizeof(e->name) == sizeof(entry.name));
    std::memcpy(e->name, entry.name, sizeof(e->name));
    e->kind = ToC(entry.kind);
    e->size = entry.size;
    return true;
}
void os_dir_close(os_dir* d) { delete ToHost(d); }

// ---- the process ----
bool os_stderr_shown(void) { return host::IsStderrShown(); }
char** os_args(int* argc, char** argv) { return host::GetArguments(argc, argv); }
int os_no_aslr(char** argv) { return host::DisableAddressRandomization(argv); }
int os_data_home(char* out, size_t cap) { return host::GetDataHome(out, cap); }
uint32_t hos_game_path_a(char* buf, uint32_t size) { return host::GetGamePath(buf, size); }

}  // extern "C"
