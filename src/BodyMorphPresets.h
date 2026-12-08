#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

// Saved body shapes: a named set of morph values you can put on any character
namespace OS::BodyMorphPresets {
    struct Shape {
        std::string id;    // the file stem, which is what makes it unique on disk
        std::string name;  // the Preset name inside the file
        std::string set;   // the slider set it was built against
        std::vector<std::pair<std::string, float>> values;  // fractions, not percent
        bool        exported{ false };  // a copy exists under SliderPresets
    };

    struct Library {
        std::vector<Shape> shapes;
        std::string        diagnostic;
    };

    // Re-read Fitting Room's shape folder. Cheap: a handful of small files.
    void Reload();

    [[nodiscard]] std::shared_ptr<const Library> Get();

    bool Save(const std::string& a_name, const std::string& a_set,
              const std::vector<std::pair<std::string, float>>& a_values);

    bool Delete(const std::string& a_id);

    bool SetExported(const std::string& a_id, bool a_exported);

    [[nodiscard]] const Shape* Find(const Library& a_library, const std::string& a_id);
}  // namespace OS::BodyMorphPresets
