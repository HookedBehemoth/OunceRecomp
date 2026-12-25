#pragma once

#include <cstdint>

namespace host::media {

/// A key or mouse button by Windows' virtual-key number, which the key settings are written in. 'A' to 'Z' and '0' to '9'
/// are their characters (os.h's VK_* are the same numbers for C)
enum class Key : uint8_t {
    MouseLeft = 0x01,
    MouseRight = 0x02,
    MouseMiddle = 0x04,
    Mouse4 = 0x05,   ///< at the side
    Mouse5 = 0x06,
    Backspace = 0x08,
    Tab = 0x09,
    Return = 0x0d,
    Shift = 0x10,     ///< either one
    Control = 0x11,   ///< either one
    Alt = 0x12,       ///< either one
    Pause = 0x13,
    CapsLock = 0x14,
    Escape = 0x1b,
    Space = 0x20,
    PageUp = 0x21,
    PageDown = 0x22,
    End = 0x23,
    Home = 0x24,
    Left = 0x25,
    Up = 0x26,
    Right = 0x27,
    Down = 0x28,
    Insert = 0x2d,
    Delete = 0x2e,
    Digit0 = '0',
    LetterA = 'A',
    Pad0 = 0x60,
    PadMultiply = 0x6a,
    PadAdd = 0x6b,
    PadSubtract = 0x6d,
    PadDecimal = 0x6e,
    PadDivide = 0x6f,
    F1 = 0x70,
    LeftShift = 0xa0,
    RightShift = 0xa1,
    LeftControl = 0xa2,
    RightControl = 0xa3,
    LeftAlt = 0xa4,
    RightAlt = 0xa5,
    Semicolon = 0xba,
    Plus = 0xbb,
    Comma = 0xbc,
    Minus = 0xbd,
    Period = 0xbe,
    Slash = 0xbf,
    Grave = 0xc0,
    LeftBracket = 0xdb,
    Backslash = 0xdc,
    RightBracket = 0xdd,
    Apostrophe = 0xde,
};

}  // namespace host::media
