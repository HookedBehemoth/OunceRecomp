#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "host/host_Mutex.h"

/// The settings' store. It knows no setting itself: boot registers the table of them, and a key is a place in that table
/// with its value's type, so that a read is a load and no search by name.
namespace host {

enum class SettingType : uint8_t {
    Bool,
    Int,
    Float,
    Choice,   ///< one of named choices, by its index
    String,
};

enum class SettingScope : uint8_t {
    Dev,    ///< given on the command line alone, and never kept
    User,   ///< kept in the options file; a change while the game runs is written back
};

/// A setting's row in the table
struct SettingInfo {
    const char* pKey;
    SettingType type;
    SettingScope scope;
    double defaultValue;    ///< (a Choice's: its index; a String has none here)
    double low, high;       ///< (Int, Float) the range it takes
    const char* pChoices;   ///< (Choice) "a|b|c"
    const char* pDefaultText;   ///< (String)
    const char* pUse;       ///< what it does
};

/// (Choice) the value's index
struct SettingChoice {
    int index;
};

/// A setting by its place in the table: T is bool, int64_t, double, SettingChoice or const char*
template <typename T>
struct SettingKey {
    int index = -1;
};

/// A setting's value as the store holds it. Numbers are doubles: an int64_t fits one up to 2^53, more than any range
struct SettingValue {
    std::atomic<double> number{0};   ///< (a String's: whether it is given and not empty)
    const char* pText = "";
    bool isGiven = false;      ///< by the options file, --set or a change
    bool isFromFile = false;
};

class Settings {
public:
    constexpr Settings() = default;
    Settings(const Settings&) = delete;
    Settings& operator=(const Settings&) = delete;

    /// The table, and a value for each of its rows; every setting at its default. Both stay for the process's life
    void Register(std::span<const SettingInfo> infos, std::span<SettingValue> values);
    bool IsRegistered() const { return !m_Infos.empty(); }

    /// The options file (--options <file>, else `pDefaultFile` in the game folder), then every --set key=value over it. Both
    /// are taken out of the arguments, whose new count it returns. --list-settings prints the table and ends the process;
    /// so does a --set that is no setting's or not a value the setting takes
    int ReadArguments(int count, char** ppArguments, const char* pDefaultFile);
    /// To the log: what ReadArguments found, and every value not the default
    void Report() const;

    bool Get(SettingKey<bool> key) const { return Read(key.index) != 0; }
    int64_t Get(SettingKey<int64_t> key) const { return static_cast<int64_t>(Read(key.index)); }
    double Get(SettingKey<double> key) const { return Read(key.index); }
    int Get(SettingKey<SettingChoice> key) const { return static_cast<int>(Read(key.index)); }
    const char* Get(SettingKey<const char*> key) const { return At(key.index).pText; }

    // By index, for a caller without a typed key
    double Read(int index) const { return At(index).number.load(std::memory_order_relaxed); }
    const char* ReadText(int index) const;
    bool IsGiven(int index) const { return At(index).isGiven; }
    const SettingInfo& GetInfo(int index) const {
        (void)At(index);
        return m_Infos[static_cast<size_t>(index)];
    }
    /// Any setting's value as text, a Choice's by its name: pOut
    const char* Format(int index, char* pOut, size_t capacity) const;
    /// A user setting changed while the game runs: kept in the options file, whose other lines stay. Anything else, or a value
    /// that the setting does not take, stops the process
    void Write(int index, double value);

private:
    const SettingValue& At(int index) const {
        if (static_cast<size_t>(index) >= m_Values.size()) [[unlikely]] StopNoSuchSetting(index);
        return m_Values[static_cast<size_t>(index)];
    }
    [[noreturn]] static void StopNoSuchSetting(int index);

    int Find(const char* pKey, size_t length) const;
    bool Parse(int index, const char* pText, char* pError, size_t capacity);
    void ReadFile();
    void WriteFile(int index);
    void PrintTable() const;
    void Note(const char* pFormat, ...) __attribute__((format(printf, 2, 3)));

    std::span<const SettingInfo> m_Infos;
    std::span<SettingValue> m_Values;
    Mutex m_WriteMutex;
    char m_Path[4096] = {};    ///< the options file's
    char m_Notes[4096] = {};   ///< what the start found, for Report once the log is open
    size_t m_NotesLength = 0;
};

/// The process's
Settings& GetSettings();

}  // namespace host
