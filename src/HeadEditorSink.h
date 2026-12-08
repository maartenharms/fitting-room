#pragma once

namespace OS::HeadEditorSink {
    // Register the MenuOpenCloseEvent sink against RE::UI. Call once at
    // kDataLoaded, alongside the other UI sinks.
    void Register();

    // Drop the open-edge reading of a character-editor visit
    void Forget();
}  // namespace OS::HeadEditorSink
