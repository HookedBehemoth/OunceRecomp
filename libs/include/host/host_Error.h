#pragma once

#include <utility>

namespace host {

/// Why a call failed, when its caller tells the reasons apart (os.h's OS_E* are the same numbers)
enum class Error : int {
    None = 0,
    Failed = -1,     ///< anything not below
    NotFound = -2,   ///< no such file or folder, or a part of the path is missing
    Exists = -3,
    Access = -4,     ///< not allowed, or a folder where a file was asked for
    NoMemory = -5,
    TimedOut = -6,
    NotEmpty = -7,   ///< a folder still holding something
    Invalid = -8,
    NoSpace = -9,    ///< the disk, or the user's share of it, is full
    LostLink = -10,  ///< a link on the way leads to nothing: its disk may be away
};
/// Why, in words for the log
const char* GetErrorText(Error error);

/// A value, or why there is none
template <typename T>
class Result {
public:
    Result(T&& value) : m_Value(std::move(value)) {}
    Result(Error error) : m_Error(error) {}

    explicit operator bool() const { return m_Error == Error::None; }
    Error GetError() const { return m_Error; }
    T& operator*() { return m_Value; }
    T* operator->() { return &m_Value; }

private:
    T m_Value{};
    Error m_Error = Error::None;
};

}  // namespace host
