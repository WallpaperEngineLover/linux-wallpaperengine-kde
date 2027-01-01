#include "WallpaperEngine/Debugging/CallStack.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using WallpaperEngine::Debugging::CallStack;

namespace {
[[gnu::noinline]] size_t callsBelow (volatile int depth) {
    if (depth > 0) {
	const size_t calls = callsBelow (depth - 1);

	// keeps the compiler from turning the recursion into a loop
	depth = 0; //-V1001
	return calls;
    }

    std::vector<CallStack::CallInfo> calls;

    CallStack::GetCalls (calls);
    return calls.size ();
}
}

TEST_CASE ("a call stack deeper than the buffer is cut off", "[debugging]") {
    CHECK (callsBelow (3) > 3);
    CHECK (callsBelow (1000) == 256);
}
