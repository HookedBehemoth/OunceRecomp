// What the program around the translated code gives it: the tests have no game, so a call of it stops them
#include <cstdio>
#include <cstdlib>

#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"

namespace engine {

void Fatal(const char* pMessage) {
    std::fprintf(stderr, "fatal: %s\n", pMessage);
    std::abort();
}

CodeResult RunCode(const char* pName, const void*, const CodeRegisters&) {
    std::fprintf(stderr, "a call of the game's code: %s\n", pName);
    std::abort();
}

}  // namespace engine
