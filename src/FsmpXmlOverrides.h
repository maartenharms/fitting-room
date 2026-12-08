#pragma once

namespace RE {
    class NiAVObject;
}

namespace OS::FsmpXmlOverrides {
    // kDataLoaded: read the map
    void Load();

    // If a_root (a wig root FR just claimed) carries a physics xml the map names, point the extra data at the
    // replacement
    bool SwapIfMapped(RE::NiAVObject* a_root);
}  // namespace OS::FsmpXmlOverrides
