#pragma once

namespace OS::NpcLoadSink {
    // RE-apply a follower's look when her 3D comes back
    void Register();  // event sink; call at kDataLoaded alongside the others
}  // namespace OS::NpcLoadSink
