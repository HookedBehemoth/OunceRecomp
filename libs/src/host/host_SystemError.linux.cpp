#include "host_SystemError.h"

#include <cerrno>

namespace host {

Error ToError(unsigned long systemError) {
    switch (systemError) {
        case 0: return Error::None;
        case ENOENT:
        case ENOTDIR: return Error::NotFound;
        case EEXIST: return Error::Exists;
        case EACCES:
        case EPERM:
        case EISDIR:
        case EROFS: return Error::Access;
        case ENOMEM: return Error::NoMemory;
        case ETIMEDOUT: return Error::TimedOut;
        case ENOTEMPTY: return Error::NotEmpty;
        case EINVAL: return Error::Invalid;
        case ENOSPC:
        case EDQUOT: return Error::NoSpace;
        default: return Error::Failed;
    }
}

Error GetLastSystemError() { return ToError(static_cast<unsigned long>(errno)); }

}  // namespace host
