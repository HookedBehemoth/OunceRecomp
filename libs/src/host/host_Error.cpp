#include "host/host_Error.h"

namespace host {

const char* GetErrorText(Error error) {
    switch (error) {
    case Error::None: return "no error";
    case Error::NotFound: return "not there";
    case Error::Exists: return "there already";
    case Error::Access: return "not allowed";
    case Error::NoMemory: return "out of memory";
    case Error::TimedOut: return "timed out";
    case Error::NotEmpty: return "not empty";
    case Error::Invalid: return "not a valid name or value";
    case Error::NoSpace: return "the disk is full";
    case Error::LostLink: return "a link leads to nothing: is its disk there?";
    case Error::Failed: break;
    }
    return "the PC's file system failed";
}

}  // namespace host
