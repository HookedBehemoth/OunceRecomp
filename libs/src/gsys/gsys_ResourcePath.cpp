#include <cstring>

#include "gsys/gsys_ModelActorInfo.h"

namespace gsys {

namespace {

bool StartsWith(const char* pText, const char* pStart) {
    return std::strncmp(pText, pStart, std::strlen(pStart)) == 0;
}

bool EndsWith(const char* pText, const char* pEnd) {
    const usize length = std::strlen(pText);
    const usize endLength = std::strlen(pEnd);
    return length >= endLength && std::strcmp(pText + length - endLength, pEnd) == 0;
}

/// The name in a path, without folder and ending
struct BaseName : sead::FixedSafeString<0x100> {
    explicit BaseName(const char* pPath) {
        const char* pName = pPath;
        for (const char* p = pPath; *p; ++p) {
            if (*p == '/' || *p == '\\') pName = p + 1;
        }
        copy(pName, static_cast<s32>(std::strrchr(pPath, '.') - pName));
    }
};

const char* SkipWorkFolder(const char* pPath) {
    for (const char* pFolder : {"Work/", "/Work/"}) {
        if (StartsWith(pPath, pFolder)) return pPath + std::strlen(pFolder);
    }
    return pPath;
}

}  // namespace

void ResolveParamPath(sead::BufferedSafeString& out, const char* pReference) {
    if (pReference[0] == '?') {
        out.copy(pReference + 1);
        return;
    }
    if (ResolvePhysicsPath(out, pReference, 0)) return;

    const char* pPath = SkipWorkFolder(pReference);
    const char* pDot = std::strrchr(pPath, '.');
    if (pDot == nullptr || pDot[1] == '\0') {
        out.copy(pPath);
        return;
    }
    const char* pType = pDot + 1;
    if (std::strcmp(pType, "gyml") == 0 || std::strcmp(pType, "phlik") == 0) {
        out.copy(pPath, static_cast<s32>(pDot - pPath));
        out.appendFormat(".b%s", pType);
    } else if (StartsWith(pPath, "Logic") && (EndsWith(pPath, "logic.root.ain") || EndsWith(pPath, "logic.module.ain"))) {
        out.format("Logic/%s.ainb", BaseName(pPath).cstr());
    } else if (std::strcmp(pType, "ain") == 0) {
        out.format("AI/%s.ainb", BaseName(pPath).cstr());
    } else if (std::strcmp(pType, "as") == 0) {
        out.format("AS/%s.asb", BaseName(pPath).cstr());
    } else if (StartsWith(pPath, "Banc/Scene/") && std::strcmp(pType, "json") == 0) {
        out.copy("Banc/");
        const char* pName = pPath + std::strlen("Banc/Scene/");
        out.append(pName, static_cast<s32>(pDot - pName));
        out.append(".byml", static_cast<s32>(std::strlen(".byml")));
    } else {
        out.format("%sb", pPath);
    }
}

}  // namespace gsys
