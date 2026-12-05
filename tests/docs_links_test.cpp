// Keeps the markdown docs' links working: in README.md, CODE_STYLE.md, CMAKE_STYLE.md and docs/*.md (read from the
// source tree through IMLUI_DOCS_DIR), every relative link `[text](target)` names a file that exists, and its
// `#anchor`, when the target is a markdown file, names one of its headings by GitHub's rules (lowercase, punctuation
// dropped, spaces become hyphens, a repeated heading gets `-1`, `-2`, ...). External links (`scheme:`) aren't checked. Also, a table row (`| ... |`)
// must not follow a paragraph line directly: such a row isn't part of the table above it, and renders as text.
// Fenced code blocks are skipped, and inline code spans hold no links.
#include <gtest/gtest.h>

import std;

namespace {

namespace fs = std::filesystem;

std::string readFile(const fs::path& file) {
    std::ifstream in{file, std::ios::binary};
    std::string text{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    std::erase(text, '\r'); // a checkout may have CRLF line ends
    return text;
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in{text};
    for (std::string line; std::getline(in, line);)
        out.push_back(line);
    return out;
}

bool isFence(std::string_view line) {
    const std::size_t start = line.find_first_not_of(' ');
    return start != std::string_view::npos &&
           (line.substr(start).starts_with("```") || line.substr(start).starts_with("~~~"));
}

/// The lines of `text` outside fenced code blocks, with their line numbers (1-based); the fences read as empty.
std::vector<std::pair<int, std::string>> proseLines(const std::string& text) {
    std::vector<std::pair<int, std::string>> out;
    bool inCode = false;
    int number = 0;
    for (const std::string& line : lines(text)) {
        ++number;
        if (isFence(line)) {
            inCode = !inCode;
            out.emplace_back(number, "");
        } else if (!inCode) {
            out.emplace_back(number, line);
        }
    }
    return out;
}

/// `line` without the contents of its inline code spans (`a`, ``a``): their backticks stay.
std::string withoutCode(std::string_view line) {
    std::string out;
    for (std::size_t i = 0; i < line.size();) {
        if (line[i] != '`') {
            out += line[i++];
            continue;
        }
        std::size_t ticks = 0;
        while (i + ticks < line.size() && line[i + ticks] == '`')
            ++ticks;
        const std::string fence(ticks, '`');
        const std::size_t close = line.find(fence, i + ticks);
        out += fence;
        if (close == std::string_view::npos) {
            i += ticks;
            continue;
        }
        out += fence;
        i = close + ticks;
    }
    return out;
}

/// GitHub's anchor for a heading's text: lowercase; letters, digits, `_`, `-` and non-ASCII kept, spaces become `-`,
/// everything else is dropped. Markdown in the heading (code spans, emphasis) is dropped with it.
std::string slug(std::string_view heading) {
    std::string out;
    for (const char c : heading) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x80 || std::isalnum(u) || c == '_' || c == '-')
            out += static_cast<char>(u < 0x80 ? std::tolower(u) : u);
        else if (c == ' ')
            out += '-';
    }
    return out;
}

/// The anchors of a markdown file's headings.
std::set<std::string> anchors(const std::string& text) {
    std::set<std::string> out;
    std::map<std::string, int> seen;
    for (const auto& [number, line] : proseLines(text)) {
        const std::size_t hashes = line.find_first_not_of('#');
        if (hashes == 0 || hashes > 6 || hashes == std::string::npos || line[hashes] != ' ') continue;
        std::string_view heading{line};
        heading.remove_prefix(hashes + 1);
        while (!heading.empty() && heading.back() == ' ')
            heading.remove_suffix(1);
        const std::string base = slug(heading);
        const int n = seen[base]++;
        out.insert(n == 0 ? base : base + "-" + std::to_string(n));
    }
    return out;
}

struct Doc {
    fs::path path;
    std::string text;
};

class DocsLinks : public ::testing::Test {
protected:
    void SetUp() override {
        const fs::path docs = fs::path{IMLUI_DOCS_DIR};
        const fs::path root = docs.parent_path();
        for (const fs::path& file : {root / "README.md", root / "CODE_STYLE.md", root / "CMAKE_STYLE.md"})
            m_docs.push_back({file.lexically_normal(), readFile(file)});
        for (const fs::directory_entry& entry : fs::directory_iterator{docs})
            if (entry.path().extension() == ".md")
                m_docs.push_back({entry.path().lexically_normal(), readFile(entry.path())});
        for (const Doc& doc : m_docs)
            m_anchors[doc.path] = anchors(doc.text);
    }

    std::vector<Doc> m_docs;
    std::map<fs::path, std::set<std::string>> m_anchors;
};

} // namespace

TEST_F(DocsLinks, RelativeLinksAndAnchorsResolve) {
    ASSERT_GT(m_docs.size(), 5u);
    // Links that are known not to resolve, as "file:target". The changelog records the history: a link of an old entry
    // to a folder the repository no longer has (the examples moved to their own repositories) stays as it was written.
    const std::set<std::string> allowed = {"changelog.md:../examples/README.md"};
    static const std::regex link{R"(\]\(([^)\s]*)[^)]*\))"};
    static const std::regex external{R"(^[A-Za-z][A-Za-z0-9+.-]*:)"};
    int checked = 0;
    for (const Doc& doc : m_docs) {
        ASSERT_FALSE(doc.text.empty()) << doc.path;
        for (const auto& [number, line] : proseLines(doc.text)) {
            const std::string prose = withoutCode(line);
            for (auto it = std::sregex_iterator{prose.begin(), prose.end(), link}; it != std::sregex_iterator{}; ++it) {
                const std::string target = (*it)[1].str();
                if (target.empty() || std::regex_search(target, external)) continue;
                if (allowed.contains(doc.path.filename().string() + ":" + target)) continue;
                ++checked;
                const std::size_t hash = target.find('#');
                const std::string file = target.substr(0, hash);
                const fs::path resolved =
                    file.empty() ? doc.path : (doc.path.parent_path() / fs::path{file}).lexically_normal();
                const std::string where = doc.path.filename().string() + ":" + std::to_string(number) + ": " + target;
                if (!file.empty() && !fs::exists(resolved)) {
                    ADD_FAILURE() << where << ": no such file";
                    continue;
                }
                if (hash == std::string::npos) continue;
                const auto found = m_anchors.find(resolved);
                if (found == m_anchors.end()) {
                    if (resolved.extension() == ".md") ADD_FAILURE() << where << ": not a checked markdown file";
                    continue;
                }
                EXPECT_TRUE(found->second.contains(target.substr(hash + 1))) << where << ": no such heading";
            }
        }
    }
    EXPECT_GT(checked, 100);
}

TEST_F(DocsLinks, TableRowsFollowTheirTable) {
    for (const Doc& doc : m_docs) {
        std::string previous;
        for (const auto& [number, line] : proseLines(doc.text)) {
            const bool previousIsText =
                previous.find_first_not_of(' ') != std::string::npos && !previous.starts_with('|');
            EXPECT_FALSE(line.starts_with('|') && previousIsText)
                << doc.path.filename().string() << ":" << number
                << ": a table row right after a paragraph line isn't part of a table (move it into its table, or "
                   "leave a blank line before a new table)";
            previous = line;
        }
    }
}
