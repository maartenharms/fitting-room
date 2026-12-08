#pragma once

#include <string>

namespace RE {
    class BSLightingShaderProperty;
}

namespace OS::MaterialReading {
    [[nodiscard]] std::string Describe(RE::BSLightingShaderProperty* a_prop);
}  // namespace OS::MaterialReading
