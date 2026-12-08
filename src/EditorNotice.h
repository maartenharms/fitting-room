#pragma once

#include <string>
#include <vector>

// The editor's empty-pane hint: a block of text centred in both axes
namespace OS::EditorNotice {
    void DrawCentred(const std::vector<std::string>& a_paragraphs);
}  // namespace OS::EditorNotice
