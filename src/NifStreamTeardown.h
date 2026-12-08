#pragma once

// What happens to the preview grid's hand-built BSStream once a parse is over, pinned where a test can read it
namespace OS::NifStreamTeardown {
    enum class Parse {
        kNotRun,   // the file never opened, or Load was never called
        kRefused,  // the engine returned false and cleaned up on its way out
        kFaulted,  // an SEH exception escaped the engine's parser
        kLoaded,   // the tree is out and referenced; the stream can go
    };

    enum class Teardown {
        kEngineDestructor,
        kAbandon,
    };

    [[nodiscard]] constexpr Teardown For(Parse a_parse) noexcept {
        return a_parse == Parse::kFaulted ? Teardown::kAbandon
                                          : Teardown::kEngineDestructor;
    }
}  // namespace OS::NifStreamTeardown
