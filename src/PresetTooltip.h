#pragma once

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace OS::PresetTooltip {
    // What the hover is owed about one preset
    struct Facts {
        // The preset's name, and it always leads
        std::string name;

        std::string author;
        std::string file;

        std::string description;

        struct Piece {
            std::string line;
            bool        unfit{ false };
            std::string reason;
        };
        std::vector<Piece> pieces;

        std::vector<std::string> missingPlugins;

        // "Requires: A.esp, B.esp", formatted by the caller because $MFR_Requires is a translated key and this file
        // cannot look one up
        std::string requiresLine;

        // Lore-friendly ownership, and the gate that decides it is shown.
        bool loreIncomplete{ false };
        int  ownedPieces{ 0 };
        int  totalPieces{ 0 };

        // Card only: what the picture actually managed to put on
        bool hasScene{ true };
        bool sceneComplete{ true };
        int  sceneResolved{ 0 };
        int  sceneTotal{ 0 };
    };

    // The hover's own wording, as formats. The caller fills them from the translation files, as this file can't look a key up
    struct Words {
        const char* mayNotFit{ "" };
        const char* mayNotFitWhy{ "" };
        const char* missingPlugin{ "" };
        const char* missingPlugins{ "" };
        const char* appliesWithout{ "" };
        const char* unfitOne{ "" };
        const char* unfitMany{ "" };
        const char* loreOwned{ "" };
        const char* noPicture{ "" };
        const char* pictureShows{ "" };
        const char* unknownAuthor{ "" };
    };

    // printf into a string, for the formats above
    template <class... Args>
    [[nodiscard]] inline std::string Format(const char* a_format, Args... a_args) {
        char buf[512]{};
        std::snprintf(buf, sizeof(buf), a_format, a_args...);
        return buf;
    }

    // A tooltip neither wraps nor scrolls, which the detail pane did both of
    inline constexpr std::size_t kWrapColumns   = 72;
    inline constexpr std::size_t kMaxDescription = 320;

    [[nodiscard]] inline std::string Wrap(const std::string& a_text,
                                          std::size_t        a_columns) {
        if (a_columns == 0 || a_text.size() <= a_columns) {
            return a_text;
        }
        std::string out;
        std::size_t lineLen = 0;
        std::size_t i       = 0;
        while (i < a_text.size()) {
            if (a_text[i] == '\n') {
                out += '\n';
                lineLen = 0;
                ++i;
                continue;
            }
            std::size_t end = a_text.find_first_of(" \n", i);
            if (end == std::string::npos) {
                end = a_text.size();
            }
            const std::size_t wordLen = end - i;
            if (lineLen != 0 && lineLen + 1 + wordLen > a_columns) {
                out += '\n';
                lineLen = 0;
            } else if (lineLen != 0) {
                out += ' ';
                ++lineLen;
            }
            out.append(a_text, i, wordLen);
            lineLen += wordLen;
            i = end;
            while (i < a_text.size() && a_text[i] == ' ') {
                ++i;  // the break consumed the space
            }
        }
        return out;
    }

    // Cut an over-long description to a whole word and say it was cut.
    [[nodiscard]] inline std::string Clip(const std::string& a_text,
                                          std::size_t        a_limit) {
        if (a_text.size() <= a_limit) {
            return a_text;
        }
        std::size_t cut = a_text.find_last_of(' ', a_limit);
        if (cut == std::string::npos || cut == 0) {
            cut = a_limit;
        }
        // Never split a UTF-8 sequence: back off to the lead byte.
        while (cut > 0 &&
               (static_cast<unsigned char>(a_text[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        std::string out = a_text.substr(0, cut);
        while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
            out.pop_back();
        }
        return out + "...";
    }

    // Join a list the way the pane's warnings did: "a, b, c".
    [[nodiscard]] inline std::string JoinCommas(
        const std::vector<std::string>& a_items) {
        std::string joined;
        for (const auto& item : a_items) {
            joined += joined.empty() ? item : ", " + item;
        }
        return joined;
    }

    // "by %s (%s)", the detail pane's own format, or "by %s" for a preset with no file, as a discovered one has none. With the
    // detail pane's own fallback for a preset that names no author
    [[nodiscard]] inline std::string Byline(const char* a_format, const char* a_formatNoFile,
                                            const std::string& a_author,
                                            const std::string& a_file, const char* a_unknown) {
        const char* format = a_file.empty() ? a_formatNoFile : a_format;
        if (!format || !*format) {
            return {};
        }
        if (a_author.empty() && a_file.empty()) {
            return {};
        }
        const char* author = a_author.empty() ? a_unknown : a_author.c_str();
        char        buf[512]{};
        std::snprintf(buf, sizeof(buf), format, author, a_file.c_str());
        return buf;
    }

    // The finished hover text
    [[nodiscard]] inline std::string Compose(const Facts&  a_facts,
                                             const char*   a_bylineFormat,
                                             const char*   a_bylineNoFile,
                                             const Words&  a_words) {
        std::string tip;
        const auto  line = [&](const std::string& a_text) {
            if (a_text.empty()) {
                return;
            }
            if (!tip.empty()) {
                tip += '\n';
            }
            tip += a_text;
        };
        // A blank line only ever separates two blocks that both have content,
        // so an outfit with no warnings never ends on a dangling gap.
        const auto blank = [&] {
            if (!tip.empty()) {
                tip += '\n';
            }
        };

        line(a_facts.name);
        line(Byline(a_bylineFormat, a_bylineNoFile, a_facts.author, a_facts.file, a_words.unknownAuthor));
        line(Wrap(Clip(a_facts.description, kMaxDescription), kWrapColumns));

        int unfit = 0;
        if (!a_facts.pieces.empty()) {
            blank();
            for (const auto& piece : a_facts.pieces) {
                if (!piece.unfit) {
                    line(piece.line);
                    continue;
                }
                ++unfit;
                line(piece.reason.empty() ? Format(a_words.mayNotFit, piece.line.c_str())
                                          : Format(a_words.mayNotFitWhy, piece.line.c_str(), piece.reason.c_str()));
            }
        }

        std::string warnings;
        const auto  warn = [&](const std::string& a_text) {
            if (a_text.empty()) {
                return;
            }
            if (!warnings.empty()) {
                warnings += '\n';
            }
            warnings += a_text;
        };

        if (!a_facts.missingPlugins.empty()) {
            warn(Format(a_facts.missingPlugins.size() == 1 ? a_words.missingPlugin : a_words.missingPlugins,
                        JoinCommas(a_facts.missingPlugins).c_str()));
            warn(a_words.appliesWithout);
        }
        if (unfit > 0) {
            warn(Format(unfit == 1 ? a_words.unfitOne : a_words.unfitMany, unfit));
        }
        warn(a_facts.requiresLine);
        if (a_facts.loreIncomplete) {
            warn(Format(a_words.loreOwned, a_facts.ownedPieces, a_facts.totalPieces));
        }
        if (!a_facts.hasScene) {
            warn(a_words.noPicture);
        } else if (!a_facts.sceneComplete) {
            warn(Format(a_words.pictureShows, a_facts.sceneResolved, a_facts.sceneTotal));
        }

        if (!warnings.empty()) {
            blank();
            line(warnings);
        }

        // An ellipsis is not a full stop, and the rule is about full stops
        const bool ellipsis =
            tip.size() >= 3 && tip.compare(tip.size() - 3, 3, "...") == 0;
        if (!tip.empty() && tip.back() == '.' && !ellipsis) {
            tip.pop_back();
        }
        return tip;
    }
}  // namespace OS::PresetTooltip
