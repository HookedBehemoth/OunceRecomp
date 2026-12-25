#include "host/host_Settings.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Process.h"

namespace host {

namespace {

constinit Settings s_Settings;

constexpr size_t kTextSize = 64;

/// The same letters, in any case. The keys' words are ASCII, and Windows' C library has no strcasecmp
bool IsSameWord(const char* pA, const char* pB, size_t length) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; };
    for (size_t i = 0; i < length; ++i) {
        if (lower(pA[i]) != lower(pB[i])) return false;
        if (pA[i] == 0) break;
    }
    return true;
}
bool IsOneOf(const char* pText, std::span<const char* const> words) {
    for (const char* pWord : words) {
        if (IsSameWord(pText, pWord, std::strlen(pWord) + 1)) return true;
    }
    return false;
}
constexpr const char* kYes[] = {"1", "true", "on", "yes"};
constexpr const char* kNo[] = {"0", "false", "off", "no"};

/// A choice's index by its name, in any case, or by its number; -1: none
int FindChoice(const char* pChoices, const char* pText) {
    int count = 0;
    for (const char* pChoice = pChoices; *pChoice; ++count) {
        const size_t length = std::strcspn(pChoice, "|");
        if (std::strlen(pText) == length && IsSameWord(pChoice, pText, length)) return count;
        pChoice += length;
        if (*pChoice == '|') ++pChoice;
    }
    char* pEnd;
    const long number = std::strtol(pText, &pEnd, 10);
    return *pText && !*pEnd && number >= 0 && number < count ? static_cast<int>(number) : -1;
}

void FormatChoice(const char* pChoices, int index, char* pOut, size_t capacity) {
    const char* pChoice = pChoices;
    for (int i = 0; i < index && pChoice; ++i) {
        pChoice = std::strchr(pChoice, '|');
        if (pChoice) ++pChoice;
    }
    std::snprintf(pOut, capacity, "%.*s", pChoice ? static_cast<int>(std::strcspn(pChoice, "|")) : 0, pChoice ? pChoice : "");
}

/// Without the spaces around it, and a byte order mark before it
char* Trim(char* pText) {
    if (std::strncmp(pText, "\xEF\xBB\xBF", 3) == 0) pText += 3;
    while (*pText == ' ' || *pText == '\t') ++pText;
    size_t length = std::strlen(pText);
    while (length != 0 && std::strchr(" \t\r\n", pText[length - 1])) pText[--length] = 0;
    return pText;
}

const char* GetName(SettingType type) {
    switch (type) {
        case SettingType::Bool: return "bool";
        case SettingType::Int: return "int";
        case SettingType::Float: return "float";
        case SettingType::Choice: return "enum";
        case SettingType::String: return "string";
    }
    return "?";
}

}  // namespace

Settings& GetSettings() { return s_Settings; }

void Settings::StopNoSuchSetting(int index) { Fatal("settings: no setting %d", index); }

void Settings::Register(std::span<const SettingInfo> infos, std::span<SettingValue> values) {
    if (infos.size() != values.size()) Fatal("settings: %zu values for %zu settings", values.size(), infos.size());
    for (size_t i = 0; i < infos.size(); ++i) {
        values[i].number.store(infos[i].defaultValue, std::memory_order_relaxed);
        values[i].pText = infos[i].pDefaultText ? infos[i].pDefaultText : "";
    }
    m_Values = values;
    m_Infos = infos;
}

void Settings::Note(const char* pFormat, ...) {
    va_list arguments;
    va_start(arguments, pFormat);
    const int length = std::vsnprintf(m_Notes + m_NotesLength, sizeof(m_Notes) - m_NotesLength, pFormat, arguments);
    va_end(arguments);
    if (length > 0 && m_NotesLength + static_cast<size_t>(length) + 1 < sizeof(m_Notes)) {
        m_NotesLength += static_cast<size_t>(length);
        m_Notes[m_NotesLength++] = '\n';
    }
}

int Settings::Find(const char* pKey, size_t length) const {
    for (size_t i = 0; i < m_Infos.size(); ++i) {
        if (std::strlen(m_Infos[i].pKey) == length && std::strncmp(m_Infos[i].pKey, pKey, length) == 0) return static_cast<int>(i);
    }
    return -1;
}

/// False: not a value the setting takes, and why in pError
bool Settings::Parse(int index, const char* pText, char* pError, size_t capacity) {
    const SettingInfo& info = m_Infos[static_cast<size_t>(index)];
    SettingValue& value = m_Values[static_cast<size_t>(index)];
    char* pEnd;
    double number = 0;
    switch (info.type) {
        case SettingType::Bool:
            number = IsOneOf(pText, kYes) ? 1 : 0;
            if (number == 0 && !IsOneOf(pText, kNo)) {
                std::snprintf(pError, capacity, "%s takes 1 or 0, not \"%s\"", info.pKey, pText);
                return false;
            }
            break;
        case SettingType::Int: {
            const long long parsed = std::strtoll(pText, &pEnd, 0);
            number = static_cast<double>(parsed);
            if (!*pText || *pEnd || number < info.low || number > info.high) {
                std::snprintf(pError, capacity, "%s takes a whole number from %.0f to %.0f, not \"%s\"", info.pKey, info.low, info.high, pText);
                return false;
            }
            break;
        }
        case SettingType::Float:
            number = std::strtod(pText, &pEnd);
            if (!*pText || *pEnd || !(number >= info.low && number <= info.high)) {
                std::snprintf(pError, capacity, "%s takes a number from %g to %g, not \"%s\"", info.pKey, info.low, info.high, pText);
                return false;
            }
            break;
        case SettingType::Choice: {
            const int choice = FindChoice(info.pChoices, pText);
            if (choice < 0) {
                std::snprintf(pError, capacity, "%s takes one of %s, not \"%s\"", info.pKey, info.pChoices, pText);
                return false;
            }
            number = choice;
            break;
        }
        case SettingType::String:
            value.pText = strdup(pText);
            number = *pText != 0;
            break;
    }
    value.number.store(number, std::memory_order_relaxed);
    return true;
}

void Settings::ReadFile() {
    FILE* pFile = std::fopen(m_Path, "r");
    if (!pFile) return;
    char line[512], error[256];
    int lines = 0;
    while (std::fgets(line, sizeof(line), pFile)) {
        char* pLine = Trim(line);
        if (!*pLine || std::strchr("#;[", *pLine)) continue;
        ++lines;
        char* pEquals = std::strchr(pLine, '=');
        const int index = pEquals ? Find(pLine, static_cast<size_t>(pEquals - pLine)) : -1;
        if (index < 0 || m_Infos[static_cast<size_t>(index)].scope != SettingScope::User) {
            Note("settings: %s: \"%s\" is not a user setting: left out", m_Path, pLine);
            continue;
        }
        if (!Parse(index, Trim(pEquals + 1), error, sizeof(error))) {
            Note("settings: %s: %s: the default kept", m_Path, error);
            continue;
        }
        SettingValue& value = m_Values[static_cast<size_t>(index)];
        value.isGiven = value.isFromFile = true;
    }
    std::fclose(pFile);
    Note("settings: %s: %d lines", m_Path, lines);
}

void Settings::PrintTable() const {
    for (int i = 0; i < static_cast<int>(m_Infos.size()); ++i) {
        const SettingInfo& info = m_Infos[static_cast<size_t>(i)];
        char byDefault[kTextSize], now[kTextSize];
        if (info.type == SettingType::String) {
            std::snprintf(byDefault, sizeof(byDefault), "\"%s\"", info.pDefaultText);
        } else if (info.type == SettingType::Choice) {
            FormatChoice(info.pChoices, static_cast<int>(info.defaultValue), byDefault, sizeof(byDefault));
        } else {
            std::snprintf(byDefault, sizeof(byDefault), "%g", info.defaultValue);
        }
        std::printf("%-28s %-4s %-6s %-12s default %-10s", info.pKey, info.scope == SettingScope::User ? "user" : "dev", GetName(info.type),
                    Format(i, now, sizeof(now)), byDefault);
        if (info.type == SettingType::Choice) std::printf(" (%s)", info.pChoices);
        if (info.type == SettingType::Int || info.type == SettingType::Float) std::printf(" (%g to %g)", info.low, info.high);
        std::printf("  %s\n", info.pUse);
    }
}

int Settings::ReadArguments(int count, char** ppArguments, const char* pDefaultFile) {
    const auto takesNext = [&](int i, const char* pName) { return std::strcmp(ppArguments[i], pName) == 0 && i + 1 < count; };
    // (--options first: --set goes over the file's values, wherever it stands)
    const char* pFile = nullptr;
    for (int i = 1; i < count; ++i) {
        if (takesNext(i, "--options")) pFile = ppArguments[++i];
    }
    if (pFile) {
        std::snprintf(m_Path, sizeof(m_Path), "%s", pFile);
    } else {
        GetGameFile(m_Path, sizeof(m_Path), pDefaultFile);
    }
    ReadFile();

    int kept = 1;
    for (int i = 1; i < count; ++i) {
        if (takesNext(i, "--options")) {
            ++i;
            continue;
        }
        if (!takesNext(i, "--set")) {
            ppArguments[kept++] = ppArguments[i];
            continue;
        }
        const char* pSet = ppArguments[++i];
        const char* pEquals = std::strchr(pSet, '=');
        const int index = pEquals ? Find(pSet, static_cast<size_t>(pEquals - pSet)) : -1;
        if (index < 0) {
            std::fprintf(stderr, "--set %s: no such setting (--list-settings lists them)\n", pSet);
            std::exit(2);
        }
        char error[256];
        if (!Parse(index, pEquals + 1, error, sizeof(error))) {
            std::fprintf(stderr, "--set: %s\n", error);
            std::exit(2);
        }
        SettingValue& value = m_Values[static_cast<size_t>(index)];
        value.isGiven = true;
        value.isFromFile = false;
    }
    ppArguments[kept] = nullptr;
    for (int i = 1; i < kept; ++i) {
        if (std::strcmp(ppArguments[i], "--list-settings") == 0) {
            PrintTable();
            std::exit(0);
        }
    }
    return kept;
}

void Settings::Report() const {
    if (m_NotesLength != 0) Log("%.*s", static_cast<int>(m_NotesLength) - 1, m_Notes);
    for (int i = 0; i < static_cast<int>(m_Infos.size()); ++i) {
        const SettingValue& value = m_Values[static_cast<size_t>(i)];
        if (!value.isGiven) continue;
        const SettingInfo& info = m_Infos[static_cast<size_t>(i)];
        char text[kTextSize];
        Log("settings: %s = %s (%s)", info.pKey, info.type == SettingType::String ? value.pText : Format(i, text, sizeof(text)),
            value.isFromFile ? "the options file" : "--set");
    }
}

const char* Settings::ReadText(int index) const {
    if (GetInfo(index).type != SettingType::String) Fatal("settings: %s is not a string", GetInfo(index).pKey);
    return At(index).pText;
}

const char* Settings::Format(int index, char* pOut, size_t capacity) const {
    const SettingInfo& info = GetInfo(index);
    if (info.type == SettingType::String) {
        std::snprintf(pOut, capacity, "%s", At(index).pText);
    } else if (info.type == SettingType::Choice) {
        FormatChoice(info.pChoices, static_cast<int>(Read(index)), pOut, capacity);
    } else {
        std::snprintf(pOut, capacity, "%g", Read(index));
    }
    return pOut;
}

/// The options file again with the setting's line set to its value, or added, through a temporary file
void Settings::WriteFile(int index) {
    const char* pKey = m_Infos[static_cast<size_t>(index)].pKey;
    const size_t keyLength = std::strlen(pKey);
    char text[kTextSize], path[sizeof(m_Path) + 8], line[512];
    Format(index, text, sizeof(text));
    std::snprintf(path, sizeof(path), "%s.new", m_Path);
    FILE *pIn = std::fopen(m_Path, "r"), *pOut = std::fopen(path, "w");
    if (!pOut) {
        Log("settings: %s cannot be written: %s = %s not kept", path, pKey, text);
        if (pIn) std::fclose(pIn);
        return;
    }
    bool isWritten = false;
    while (pIn && std::fgets(line, sizeof(line), pIn)) {
        const char* pLine = line + std::strspn(line, " \t");
        if (std::strncmp(pLine, pKey, keyLength) != 0 || (pLine[keyLength] != '=' && pLine[keyLength] != ' ')) {
            std::fputs(line, pOut);
            continue;
        }
        if (!isWritten) std::fprintf(pOut, "%s=%s\n", pKey, text);
        isWritten = true;
    }
    if (!isWritten) std::fprintf(pOut, "%s=%s\n", pKey, text);
    if (pIn) std::fclose(pIn);
    std::fclose(pOut);
    if (Rename(path, m_Path, Replace::Yes) != Error::None) {
        Log("settings: %s cannot be replaced: %s = %s not kept", m_Path, pKey, text);
    } else {
        Log("settings: %s = %s, kept in %s", pKey, text, m_Path);
    }
}

void Settings::Write(int index, double number) {
    const SettingInfo& info = GetInfo(index);
    if (info.scope != SettingScope::User) Fatal("settings: %s is a dev setting: it is not changed while the game runs", info.pKey);
    if (info.type == SettingType::String) Fatal("settings: %s is a string", info.pKey);
    if (info.type == SettingType::Choice) {
        char name[kTextSize] = "";
        if (number >= 0) FormatChoice(info.pChoices, static_cast<int>(number), name, sizeof(name));
        if (!*name) Fatal("settings: %s has no choice %g", info.pKey, number);
    } else if (info.type != SettingType::Bool && !(number >= info.low && number <= info.high)) {
        Fatal("settings: %s = %g is outside %g to %g", info.pKey, number, info.low, info.high);
    }
    const ScopedLock lock(m_WriteMutex);
    SettingValue& value = m_Values[static_cast<size_t>(index)];
    value.number.store(number, std::memory_order_relaxed);
    value.isGiven = value.isFromFile = true;
    WriteFile(index);
}

}  // namespace host
