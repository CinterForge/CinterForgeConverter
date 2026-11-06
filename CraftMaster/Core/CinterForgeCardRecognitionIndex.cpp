#include "CinterForgeCardRecognitionIndex.h"
#include "CraftMaster/Core/CraftMasterCardRecognitionRanking.h"
#include "CraftMaster/FormatSupport/rapidjson/include/rapidjson/document.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace {

struct RegistryCard {
    std::string uci;
    std::string name;
    std::string setName;
    std::string setCode;
    std::string year;
    std::string collector;
    std::string typeLine;
    std::string oracleText;
    std::string lang;
};

struct QuickIndex {
    std::vector<RegistryCard> cards;
    std::unordered_map<std::string, std::vector<std::size_t>> setCollectorOffsets;
    std::unordered_map<std::string, std::vector<std::size_t>> setYearCollectorOffsets;
    std::unordered_map<std::string, std::vector<std::size_t>> nameOffsets;
    std::unordered_map<std::string, std::vector<std::size_t>> nameYearOffsets;
    std::unordered_map<std::string, std::vector<std::size_t>> nameTokenOffsets;
    std::unordered_map<std::size_t, std::vector<std::string>> nameKeysByCompactLength;
    std::unordered_map<std::string, std::size_t> registryIDOffsets;
};

struct CompactImageSignature {
    std::string uci;
    std::string ahash;
    std::string dhash;
    std::vector<double> avgRGB;
};

struct ImageSignatureIndex {
    std::vector<CompactImageSignature> signatures;
    std::unordered_map<std::string, std::vector<std::size_t>> byUCI;
};

struct RecognitionHints {
    std::string likelyName;
    std::string normalizedLikelyName;
    std::vector<std::string> normalizedExactNameCandidates;
    std::vector<std::string> normalizedNameCandidates;
    std::vector<std::string> nameTokens;
    std::string collectorNumber;
    std::string setCode;
    std::string year;
    std::vector<std::string> years;
    bool hasStrongNameSignal = false;
};

struct CandidateHit {
    std::size_t offset = 0;
    std::string mode;
    double bonus = 0.0;
    std::string detail;
};

std::mutex gMutex;
std::unordered_map<std::string, QuickIndex> gIndexes;
std::unordered_map<std::string, ImageSignatureIndex> gImageSignatureIndexes;
thread_local std::filesystem::path gRegistryPathOverride;
thread_local std::filesystem::path gImageSignaturePathOverride;

struct ScopedRecognitionFiles {
    std::filesystem::path oldRegistry;
    std::filesystem::path oldSignatures;
    ScopedRecognitionFiles(const std::string& registryPath, const std::string& signaturePath)
        : oldRegistry(gRegistryPathOverride), oldSignatures(gImageSignaturePathOverride) {
        gRegistryPathOverride = registryPath;
        gImageSignaturePathOverride = signaturePath;
    }
    ~ScopedRecognitionFiles() {
        gRegistryPathOverride = oldRegistry;
        gImageSignaturePathOverride = oldSignatures;
    }
};

std::string trim(std::string value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.erase(value.begin());
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
    return value;
}

std::string normalize(const std::string& input) {
    std::string out;
    bool spaced = false;
    for (unsigned char c : input) {
        if (std::isalnum(c)) {
            out.push_back(static_cast<char>(std::tolower(c)));
            spaced = false;
        } else if (!out.empty() && !spaced) {
            out.push_back(' ');
            spaced = true;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string compact(const std::string& input) {
    std::string out;
    for (char c : normalize(input)) if (c != ' ') out.push_back(c);
    return out;
}

std::string normalizeHeader(const std::string& input) {
    std::string out;
    for (unsigned char c : input) if (std::isalnum(c)) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

std::string normalizedCollectorKey(const std::string& value) {
    const std::string v = trim(value);
    std::string digits;
    for (char c : v) {
        if (!std::isdigit(static_cast<unsigned char>(c))) break;
        digits.push_back(c);
    }
    if (!digits.empty()) return digits;
    return normalize(v);
}

std::string key(std::initializer_list<std::string> parts) {
    std::string out;
    bool first = true;
    for (const auto& part : parts) {
        if (!first) out.push_back('|');
        first = false;
        out += normalize(part);
    }
    return out;
}

std::set<std::string> significantTokens(const std::string& text) {
    static const std::set<std::string> stop = {
        "the","and","or","of","to","in","a","an","for","from","with","by","on","it","is","are"
    };
    std::set<std::string> result;
    std::istringstream in(normalize(text));
    std::string token;
    while (in >> token) {
        if (token.size() >= 3 && !stop.count(token)) result.insert(token);
    }
    return result;
}

std::vector<std::string> nonemptyLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (!line.empty()) lines.push_back(line);
    }
    return lines;
}

bool containsYear(const std::string& text) {
    static const std::regex re("\\b(?:19[3-9][0-9]|20[0-9]{2})\\b", std::regex::icase);
    return std::regex_search(text, re);
}

std::vector<std::string> allYears(const std::string& text) {
    static const std::regex re("\\b(?:©|\\(c\\)|c)?\\s*((?:199[0-9])|(?:20[0-9]{2}))\\b", std::regex::icase);
    std::vector<std::string> years;
    std::unordered_set<std::string> seen;
    for (std::sregex_iterator it(text.begin(), text.end(), re), end; it != end; ++it) {
        const std::string year = (*it)[1].str();
        if (seen.insert(year).second) years.push_back(year);
    }
    return years;
}

std::string usableTitlePrefix(std::string value) {
    static const std::regex typeRe("\\b(?:legendary\\s+)?(?:artifact|battle|basic|creature|enchantment|instant|kindred|land|planeswalker|sorcery|spell|trap|monster|trainer|energy|pokemon|pok.mon)\\b", std::regex::icase);
    std::smatch m;
    if (std::regex_search(value, m, typeRe) && m.position() > 0) value = value.substr(0, static_cast<std::size_t>(m.position()));
    value = std::regex_replace(value, std::regex("[—_\\-]{2,}.*$"), " ");
    value = std::regex_replace(value, std::regex("\\s+[0-9WUBRGCX/{}()|•·]+\\s*$", std::regex::icase), " ");
    return trim(value);
}

std::vector<std::string> extractRecognitionNameCandidates(const std::vector<std::string>& lines) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    auto add = [&](const std::string& raw) {
        const std::string title = usableTitlePrefix(raw);
        const std::string n = normalize(title);
        if (n.size() < 3 || seen.count(n)) return;
        static const std::set<std::string> reject = {"creature","instant","sorcery","land","spell","trap","monster","trainer","energy"};
        if (reject.count(n) || containsYear(raw) || std::regex_search(raw, std::regex("\\b[0-9]{1,4}\\s*/\\s*[0-9]{1,4}\\b"))) return;
        seen.insert(n);
        out.push_back(title);
    };
    for (std::size_t i = 0; i < lines.size() && i < 8; ++i) add(lines[i]);
    if (out.empty()) for (const auto& line : lines) add(line);
    if (out.size() > 16) out.resize(16);
    return out;
}

std::vector<std::string> buildGenericOCRNameProbeCandidates(const std::vector<std::string>& lines) {
    static const std::set<std::string> stop = {"the","and","or","of","to","in","a","an","for","from","with","by","on","it","is","are"};
    auto tokens = [&](const std::string& text) {
        std::vector<std::string> result;
        std::istringstream in(normalize(text));
        std::string token;
        while (in >> token) {
            if (token.size() >= 3 && !stop.count(token) && !std::all_of(token.begin(), token.end(), [](char c){ return std::isdigit(static_cast<unsigned char>(c)); }))
                result.push_back(token);
        }
        return result;
    };

    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    auto add = [&](std::string value) {
        value = normalize(value);
        value = std::regex_replace(value, std::regex("\\s+[0-9]{1,4}$"), "");
        if (value.size() < 4 || !seen.insert(value).second) return;
        out.push_back(value);
    };

    for (std::size_t idx = 0; idx < lines.size() && idx < 8; ++idx) {
        const auto toks = tokens(lines[idx]);
        if (!toks.empty() && toks.front().size() >= 5) add(toks.front());
        if (toks.size() >= 2) {
            const std::size_t maxLen = std::min<std::size_t>(5, toks.size());
            for (std::size_t len = 2; len <= maxLen; ++len) {
                std::string joined;
                for (std::size_t i = 0; i < len; ++i) { if (i) joined.push_back(' '); joined += toks[i]; }
                add(joined);
            }
        }
    }

    std::string joinedLines;
    for (const auto& line : lines) { if (!joinedLines.empty()) joinedLines.push_back(' '); joinedLines += line; }
    const auto all = tokens(joinedLines);
    for (std::size_t i = 0; i < all.size() && i < 40; ++i) {
        if (all[i].size() >= 6) add(all[i]);
        if (i + 1 < all.size()) add(all[i] + " " + all[i + 1]);
        if (i + 2 < all.size()) add(all[i] + " " + all[i + 1] + " " + all[i + 2]);
    }
    if (out.size() > 80) out.resize(80);
    return out;
}

std::vector<std::string> ocrNameMatchVariants(const std::string& normalizedName) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    auto add = [&](const std::string& v) { if (v.size() >= 4 && seen.insert(v).second) out.push_back(v); };
    auto family = [&](const std::string& v) {
        if (v.size() < 4) return;
        add(v);
        std::string a = v;
        std::size_t pos = 0;
        while ((pos = a.find('m', pos)) != std::string::npos) { a.replace(pos, 1, "rn"); pos += 2; }
        add(a);
        a = v; pos = 0;
        while ((pos = a.find("rn", pos)) != std::string::npos) { a.replace(pos, 2, "m"); pos += 1; }
        add(a);
        a = v; pos = 0;
        while ((pos = a.find("cl", pos)) != std::string::npos) { a.replace(pos, 2, "d"); pos += 1; }
        add(a);
        a = v;
        for (char& c : a) { if (c == '0') c = 'o'; else if (c == '1') c = 'l'; }
        add(a);
    };
    const std::string base = compact(normalizedName);
    family(base);
    family(std::regex_replace(base, std::regex("[0-9]+$"), ""));
    return out;
}

int editDistanceBounded(const std::string& a, const std::string& b, int limit) {
    if (a == b) return 0;
    if (std::abs(static_cast<int>(a.size()) - static_cast<int>(b.size())) > limit) return limit + 1;
    std::vector<int> previous(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) previous[j] = static_cast<int>(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::vector<int> current(b.size() + 1);
        current[0] = static_cast<int>(i);
        int rowMin = current[0];
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1, previous[j - 1] + cost});
            rowMin = std::min(rowMin, current[j]);
        }
        if (rowMin > limit) return limit + 1;
        previous.swap(current);
    }
    return previous[b.size()];
}

std::string firstCollectorNumber(const std::vector<std::string>& lines) {
    static const std::regex re("\\b([0-9]{1,4})\\s*/\\s*([0-9]{2,4})\\s*[A-Z]?\\b");
    for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
        std::smatch m;
        if (!std::regex_search(*it, m, re)) continue;
        const int denominator = std::atoi(m[2].str().c_str());
        if (denominator < 20) continue;
        return m[1].str();
    }
    return {};
}

std::string firstSetCode(const std::string& joined) {
    // Keep this identical to the iOS recognition hint grammar. A looser Desktop-only
    // expression was interpreting ordinary OCR punctuation/text as a set code and then
    // activating the strong wrong-set/collector suppression in the shared scorer.
    static const std::regex strictRe("\\b([A-Z0-9]{2,6})\\s*[•·]\\s*(?:EN|FR|DE|ES|IT|PT|JA|KO|RU|ZH)\\b", std::regex::icase);
    std::smatch m;
    if (std::regex_search(joined, m, strictRe)) return normalize(m[1].str());
    return {};
}

RecognitionHints makeHints(const std::string& ocrText) {
    RecognitionHints hints;
    const auto lines = nonemptyLines(ocrText);
    const auto titleCandidates = extractRecognitionNameCandidates(lines);
    hints.likelyName = !titleCandidates.empty() ? titleCandidates.front() : (!lines.empty() ? lines.front() : std::string());
    hints.normalizedLikelyName = normalize(hints.likelyName);

    std::unordered_set<std::string> seen;
    for (const auto& value : titleCandidates) {
        const std::string n = normalize(value);
        if (n.size() >= 3 && seen.insert(n).second) hints.normalizedExactNameCandidates.push_back(n);
    }
    hints.normalizedNameCandidates = hints.normalizedExactNameCandidates;
    for (const auto& probe : buildGenericOCRNameProbeCandidates(lines)) {
        const std::string n = normalize(probe);
        if (!n.empty() && seen.insert(n).second) hints.normalizedNameCandidates.push_back(n);
    }
    if (hints.normalizedNameCandidates.size() > 80) hints.normalizedNameCandidates.resize(80);

    std::string tokenSeed = hints.normalizedLikelyName;
    if (tokenSeed.empty() && !hints.normalizedNameCandidates.empty()) tokenSeed = hints.normalizedNameCandidates.front();
    const auto toks = significantTokens(tokenSeed);
    for (const auto& token : toks) {
        hints.nameTokens.push_back(token);
        if (hints.nameTokens.size() >= 8) break;
    }

    std::string joined;
    for (const auto& line : lines) { if (!joined.empty()) joined.push_back(' '); joined += line; }
    hints.setCode = firstSetCode(joined);
    hints.collectorNumber = firstCollectorNumber(lines);
    hints.years = allYears(joined);
    if (!hints.years.empty()) hints.year = hints.years.front();
    for (const auto& candidate : hints.normalizedNameCandidates) {
        std::size_t words = 0;
        std::istringstream in(candidate);
        std::string token;
        while (in >> token) ++words;
        if (candidate.size() >= 12 || (candidate.size() >= 7 && words >= 2)) {
            hints.hasStrongNameSignal = true;
            break;
        }
    }
    return hints;
}

std::vector<std::vector<std::string>> parseCsv(const std::string& text) {
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string cur;
    bool quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '"') {
            if (quoted && i + 1 < text.size() && text[i + 1] == '"') { cur.push_back('"'); ++i; }
            else quoted = !quoted;
        } else if (ch == ',' && !quoted) {
            row.push_back(cur); cur.clear();
        } else if ((ch == '\n' || ch == '\r') && !quoted) {
            row.push_back(cur); cur.clear();
            bool any = false; for (const auto& value : row) if (!trim(value).empty()) { any = true; break; }
            if (any) rows.push_back(row);
            row.clear();
            if (ch == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
        } else cur.push_back(ch);
    }
    row.push_back(cur);
    bool any = false; for (const auto& value : row) if (!trim(value).empty()) { any = true; break; }
    if (any) rows.push_back(row);
    return rows;
}

std::string field(const std::vector<std::string>& row,
                  const std::unordered_map<std::string, std::size_t>& header,
                  std::initializer_list<const char*> aliases) {
    for (const char* alias : aliases) {
        const auto it = header.find(normalizeHeader(alias));
        if (it != header.end() && it->second < row.size()) {
            const std::string value = trim(row[it->second]);
            if (!value.empty()) return value;
        }
    }
    return {};
}

std::filesystem::path registryPath(const std::string& publisher) {
    if (!gRegistryPathOverride.empty()) return gRegistryPathOverride;
    const char* root = std::getenv("CINTERFORGE_STORAGE_ROOT");
    if (!root || !*root) root = std::getenv("CINTERFORGE_INSTALL_STORAGE_ROOT");
    if (!root || !*root) return {};
    return std::filesystem::path(root) / "Registry" / publisher / "Cards.csv";
}

bool loadRegistry(const std::string& publisher, std::vector<RegistryCard>& cards, std::string& error) {
    const auto path = registryPath(publisher);
    if (path.empty()) { error = "CINTERFORGE_STORAGE_ROOT is unavailable"; return false; }
    std::ifstream input(path, std::ios::binary);
    if (!input) { error = "registry not found: " + path.string(); return false; }
    std::ostringstream bytes; bytes << input.rdbuf();
    const auto rows = parseCsv(bytes.str());
    if (rows.size() < 2) { error = "registry is empty: " + path.string(); return false; }

    std::unordered_map<std::string, std::size_t> header;
    for (std::size_t i = 0; i < rows.front().size(); ++i) header[normalizeHeader(rows.front()[i])] = i;
    cards.clear(); cards.reserve(rows.size() - 1);
    for (std::size_t i = 1; i < rows.size(); ++i) {
        RegistryCard card;
        card.uci = field(rows[i], header, {"UCI","CardUCI","Card UCI","uci_string"});
        card.name = field(rows[i], header, {"CardName","Card Name","Name","card_name"});
        card.setName = field(rows[i], header, {"SetName","Set Name","set_name","Set"});
        card.setCode = field(rows[i], header, {"SetCode","Set Code","set_code"});
        card.year = field(rows[i], header, {"Year","ReleaseYear","Release Year"});
        card.collector = field(rows[i], header, {"CollectorNumber","Collector Number","collector_number","CardNumber","Card Number","Number"});
        card.typeLine = field(rows[i], header, {"TypeLine","Type Line","type_line","CardType","Card Type"});
        card.oracleText = field(rows[i], header, {"OracleText","Oracle Text","oracle_text","Text","RulesText","Rules Text"});
        card.lang = field(rows[i], header, {"Lang","Language","lang"});
        if (!card.uci.empty() && !card.name.empty()) cards.push_back(std::move(card));
    }
    if (cards.empty()) { error = "registry contained no usable cards: " + path.string(); return false; }
    return true;
}

QuickIndex buildIndex(std::vector<RegistryCard> cards) {
    QuickIndex index;
    index.cards = std::move(cards);
    std::unordered_map<std::size_t, std::unordered_set<std::string>> lengthKeys;
    for (std::size_t i = 0; i < index.cards.size(); ++i) {
        const RegistryCard& card = index.cards[i];
        const std::string name = normalize(card.name);
        if (name.empty()) continue;
        if (!card.uci.empty()) index.registryIDOffsets[card.uci] = i;
        const std::string set = normalize(card.setCode);
        const std::string collector = normalizedCollectorKey(card.collector);
        const std::string year = normalize(card.year);

        index.nameOffsets[name].push_back(i);
        const std::size_t compactLength = compact(name).size();
        if (lengthKeys[compactLength].insert(name).second) index.nameKeysByCompactLength[compactLength].push_back(name);

        for (const auto& token : significantTokens(name)) {
            auto& offsets = index.nameTokenOffsets[token];
            if (offsets.size() < 500) offsets.push_back(i);
        }
        if (!year.empty()) index.nameYearOffsets[key({name, year})].push_back(i);
        if (!set.empty() && !collector.empty()) {
            index.setCollectorOffsets[key({set, collector})].push_back(i);
            if (!year.empty()) index.setYearCollectorOffsets[key({set, year, collector})].push_back(i);
        }
    }
    return index;
}

const std::vector<std::size_t>* lookup(const std::unordered_map<std::string, std::vector<std::size_t>>& table,
                                       const std::string& value) {
    const auto it = table.find(value);
    return it == table.end() ? nullptr : &it->second;
}

std::vector<CandidateHit> nameFirstCandidateHits(const QuickIndex& index, const RecognitionHints& hints) {
    struct Probe { std::string compactValue; std::string source; double weight; };
    std::vector<Probe> probes;
    std::unordered_set<std::string> seenProbes;
    auto addProbe = [&](const std::string& value, const std::string& source, double weight) {
        for (const auto& variant : ocrNameMatchVariants(value)) {
            if (seenProbes.insert(variant).second) probes.push_back({variant, source, weight});
        }
    };
    if (!hints.normalizedLikelyName.empty()) addProbe(hints.normalizedLikelyName, "likely-name", 1.25);
    for (std::size_t i = 0; i < hints.normalizedExactNameCandidates.size() && i < 8; ++i) addProbe(hints.normalizedExactNameCandidates[i], "exact-title-line", 1.35);
    for (std::size_t i = 0; i < hints.normalizedNameCandidates.size() && i < 24; ++i) addProbe(hints.normalizedNameCandidates[i], "generic-name-probe", 1.0);

    std::vector<CandidateHit> hits;
    std::unordered_set<std::string> visited;
    for (const auto& probe : probes) {
        const int limit = probe.compactValue.size() >= 12 ? 3 : (probe.compactValue.size() >= 8 ? 2 : 1);
        const std::size_t minLength = std::max<std::size_t>(4, probe.compactValue.size() > static_cast<std::size_t>(limit) ? probe.compactValue.size() - limit : 4);
        const std::size_t maxLength = probe.compactValue.size() + limit;
        for (std::size_t length = minLength; length <= maxLength; ++length) {
            const auto lenIt = index.nameKeysByCompactLength.find(length);
            if (lenIt == index.nameKeysByCompactLength.end()) continue;
            for (const auto& nameKey : lenIt->second) {
                const std::string visitKey = probe.compactValue + "|" + nameKey;
                if (!visited.insert(visitKey).second) continue;
                const auto* offsets = lookup(index.nameOffsets, nameKey);
                if (!offsets) continue;
                const std::string keyCompact = compact(nameKey);
                const int distance = probe.compactValue == keyCompact ? 0 : editDistanceBounded(probe.compactValue, keyCompact, limit);
                if (distance > limit) continue;

                bool yearMatches = false;
                for (const auto& year : hints.years) {
                    const auto* yearOffsets = lookup(index.nameYearOffsets, key({nameKey, year}));
                    if (!yearOffsets) continue;
                    for (std::size_t offset : *offsets) {
                        if (std::find(yearOffsets->begin(), yearOffsets->end(), offset) != yearOffsets->end()) { yearMatches = true; break; }
                    }
                    if (yearMatches) break;
                }

                const double base = distance == 0 ? 0.72 : std::max(0.44, 0.66 - static_cast<double>(distance) * 0.10);
                const double yearBonus = yearMatches ? 0.22 : 0.0;
                const double rarityPenalty = std::min(0.08, static_cast<double>(offsets->size()) * 0.001);
                const double bonus = base + yearBonus + std::min(0.12, probe.weight * 0.04) - rarityPenalty;
                const std::string mode = distance == 0 ? "name-first" : "name-first-fuzzy";
                std::ostringstream detail;
                detail << "probe=" << probe.compactValue << " key=" << keyCompact << " dist=" << distance << " source=" << probe.source;
                std::size_t count = 0;
                for (std::size_t offset : *offsets) {
                    hits.push_back({offset, mode, bonus, detail.str()});
                    if (++count >= 40) break;
                }
            }
        }
    }
    std::sort(hits.begin(), hits.end(), [](const CandidateHit& a, const CandidateHit& b) {
        if (a.bonus != b.bonus) return a.bonus > b.bonus;
        return a.offset < b.offset;
    });
    if (hits.size() > 160) hits.resize(160);
    return hits;
}



std::filesystem::path imageSignaturePath(const std::string& publisher) {
    if (!gImageSignaturePathOverride.empty()) return gImageSignaturePathOverride;
    const auto cards = registryPath(publisher);
    return cards.empty() ? std::filesystem::path() : cards.parent_path() / "CardImageSignatures.jsonl";
}

std::string recognitionCacheKey(const std::string& publisher) {
    return publisher + "|" + registryPath(publisher).string();
}

std::string imageSignatureCacheKey(const std::string& publisher) {
    return publisher + "|" + imageSignaturePath(publisher).string();
}

std::string normalizeHash(std::string value) {
    value = trim(value);
    std::string out;
    for (unsigned char ch : value) {
        const char c = static_cast<char>(std::tolower(ch));
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')) out.push_back(c);
    }
    return out;
}

std::vector<double> jsonRGB(const rapidjson::Value& value) {
    std::vector<double> out;
    if (value.IsArray()) {
        for (auto it = value.Begin(); it != value.End() && out.size() < 3; ++it) {
            if (it->IsNumber()) out.push_back(it->GetDouble());
        }
    } else if (value.IsString()) {
        std::string s = value.GetString();
        for (char& ch : s) if (ch == '[' || ch == ']' || ch == ',') ch = ' ';
        std::istringstream in(s);
        double v = 0;
        while (out.size() < 3 && (in >> v)) out.push_back(v);
    }
    if (out.size() < 3) out.clear();
    return out;
}

std::string jsonString(const rapidjson::Value& object, const char* keyName) {
    if (!object.IsObject() || !object.HasMember(keyName)) return {};
    const auto& value = object[keyName];
    if (value.IsString()) return value.GetString();
    return {};
}

ImageSignatureIndex loadImageSignatureIndex(const std::string& publisher) {
    ImageSignatureIndex index;
    const auto path = imageSignaturePath(publisher);
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        printf("[CinterForgeCardRecognitionIndex] image signature registry missing publisher=%s file=%s\n",
               publisher.c_str(), path.string().c_str());
        return index;
    }
    std::string line;
    while (std::getline(input, line)) {
        if (trim(line).empty()) continue;
        rapidjson::Document d;
        d.Parse(line.c_str());
        if (!d.IsObject()) continue;
        CompactImageSignature sig;
        sig.uci = jsonString(d, "registry_id");
        if (sig.uci.empty()) sig.uci = jsonString(d, "uci");
        if (sig.uci.empty()) {
            sig.uci = jsonString(d, "filename");
            sig.uci = std::regex_replace(sig.uci, std::regex("\\.(jpg|jpeg|png)$", std::regex::icase), "");
        }
        sig.ahash = normalizeHash(jsonString(d, "ahash64"));
        if (sig.ahash.empty()) sig.ahash = normalizeHash(jsonString(d, "ahash"));
        sig.dhash = normalizeHash(jsonString(d, "dhash64"));
        if (sig.dhash.empty()) sig.dhash = normalizeHash(jsonString(d, "dhash"));
        if (d.HasMember("avg_rgb")) sig.avgRGB = jsonRGB(d["avg_rgb"]);
        else if (d.HasMember("registry_avg_rgb")) sig.avgRGB = jsonRGB(d["registry_avg_rgb"]);
        else if (d.HasMember("average_rgb")) sig.avgRGB = jsonRGB(d["average_rgb"]);
        if (sig.uci.empty() || (sig.ahash.empty() && sig.dhash.empty())) continue;
        const std::size_t n = index.signatures.size();
        index.signatures.push_back(std::move(sig));
        index.byUCI[index.signatures.back().uci].push_back(n);
    }
    printf("[CinterForgeCardRecognitionIndex] image signature index ready publisher=%s signatures=%zu file=%s\n",
           publisher.c_str(), index.signatures.size(), path.string().c_str());
    return index;
}

int hammingHexDistance(const std::string& aInput, const std::string& bInput) {
    const std::string a = normalizeHash(aInput);
    const std::string b = normalizeHash(bInput);
    if (a.size() < 8 || b.size() < 8) return 9999;
    const std::size_t len = std::min(a.size(), b.size());
    int dist = static_cast<int>(std::max(a.size(), b.size()) - len) * 4;
    for (std::size_t i = 0; i < len; ++i) {
        const auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return 0;
        };
        int x = nibble(a[i]) ^ nibble(b[i]);
        dist += (x & 1 ? 1 : 0) + (x & 2 ? 1 : 0) + (x & 4 ? 1 : 0) + (x & 8 ? 1 : 0);
    }
    return dist;
}

int signatureDistance(const CinterForgeCardImageSignature& scan, const CompactImageSignature& registry) {
    return std::min(hammingHexDistance(scan.dhash, registry.dhash),
                    hammingHexDistance(scan.ahash, registry.ahash));
}

double imageScoreForDistance(int distance) {
    if (distance >= 9999) return 0.0;
    if (distance <= 8) return 0.72;
    if (distance <= 14) return 0.56;
    if (distance <= 18) return 0.42;
    if (distance <= 22) return 0.30;
    if (distance <= 28) return 0.16;
    return 0.0;
}

double colorDistance(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.size() < 3 || b.size() < 3) return -1.0;
    const double dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2];
    return std::sqrt(dr * dr + dg * dg + db * db);
}

struct LocalScore {
    double score = 0.0;
    std::string reason;
};

LocalScore scoreRecordLikeIOS(const RegistryCard& card,
                              const std::string& normalizedOCR,
                              const std::set<std::string>& ocrTokens,
                              const RecognitionHints& hints) {
    double score = 0.0;
    std::vector<std::string> reasons;
    auto reason = [&](const char* value) { reasons.emplace_back(value); };

    const std::string normalizedName = normalize(card.name);
    if (!normalizedName.empty()) {
        if (!hints.normalizedLikelyName.empty() && normalizedName == hints.normalizedLikelyName) {
            score += 0.78; reason("exact name");
        } else if (normalizedOCR.find(normalizedName) != std::string::npos) {
            const auto recordNameTokens = significantTokens(normalizedName);
            if (hints.nameTokens.size() >= 2 && recordNameTokens.size() < hints.nameTokens.size()) {
                score += 0.22; reason("partial name");
            } else {
                score += 0.62; reason("name");
            }
        } else {
            const auto nameTokens = significantTokens(normalizedName);
            std::size_t overlap = 0;
            for (const auto& token : nameTokens) if (ocrTokens.count(token)) ++overlap;
            if (!nameTokens.empty() && overlap) {
                score += 0.45 * static_cast<double>(overlap) / static_cast<double>(nameTokens.size());
                reason("name tokens");
            }
        }
    }

    const auto typeTokens = significantTokens(card.typeLine);
    std::size_t typeOverlap = 0;
    for (const auto& token : typeTokens) if (ocrTokens.count(token)) ++typeOverlap;
    if (typeOverlap) { score += std::min(0.16, static_cast<double>(typeOverlap) * 0.04); reason("type"); }

    const std::string collector = normalizedCollectorKey(card.collector);
    if (!collector.empty() && normalizedOCR.find(normalize(card.collector)) != std::string::npos) {
        score += 0.18; reason("collector");
    }
    if (!hints.collectorNumber.empty() && collector == normalizedCollectorKey(hints.collectorNumber)) {
        score += 0.26; reason("collector exact");
    }

    const std::string setCode = normalize(card.setCode);
    if (!setCode.empty() && normalizedOCR.find(setCode) != std::string::npos) { score += 0.14; reason("set"); }
    if (!hints.setCode.empty() && setCode == normalize(hints.setCode)) { score += 0.28; reason("set exact"); }

    const auto ruleTokens = significantTokens(card.oracleText);
    std::size_t ruleOverlap = 0;
    for (const auto& token : ruleTokens) if (ocrTokens.count(token)) ++ruleOverlap;
    if (ruleOverlap) { score += std::min(0.12, static_cast<double>(ruleOverlap) * 0.015); reason("rules"); }

    if (!hints.setCode.empty() && !hints.collectorNumber.empty()) {
        const bool exact = setCode == normalize(hints.setCode) && collector == normalizedCollectorKey(hints.collectorNumber);
        if (!exact) { score = std::min(score, 0.56); reason("not exact set/collector"); }
    }
    if (card.lang.empty() || normalize(card.lang) == "en") score += 0.02;

    std::ostringstream joined;
    for (std::size_t i = 0; i < reasons.size(); ++i) { if (i) joined << ", "; joined << reasons[i]; }
    return {score, reasons.empty() ? "OCR text" : joined.str()};
}

void remember(std::unordered_map<std::size_t, CandidateHit>& hits,
              const std::vector<std::size_t>* offsets,
              const std::string& mode,
              double bonus,
              const std::string& detail,
              std::size_t cap = 160) {
    if (!offsets) return;
    std::size_t count = 0;
    for (std::size_t offset : *offsets) {
        CandidateHit hit{offset, mode, bonus, detail};
        const auto it = hits.find(offset);
        if (it == hits.end() || hit.bonus > it->second.bonus) hits[offset] = std::move(hit);
        if (++count >= cap) break;
    }
}

} // namespace

CinterForgeCardRecognitionIndex& CinterForgeCardRecognitionIndex::Shared() {
    static CinterForgeCardRecognitionIndex instance;
    return instance;
}

CinterForgeCardRecognitionResult CinterForgeCardRecognitionIndex::Recognize(
    const std::string& publisherInput,
    const std::string& ocrText,
    int limit,
    const CinterForgeCardImageSignature* imageSignature) {
    CinterForgeCardRecognitionResult result;
    result.publisher = publisherInput;
    std::transform(result.publisher.begin(), result.publisher.end(), result.publisher.begin(),
                   [](unsigned char c){ return static_cast<char>(std::toupper(c)); });
    limit = std::clamp(limit, 1, 50);
    const std::string normalizedOCR = normalize(ocrText);
    if (normalizedOCR.empty() && (!imageSignature || !imageSignature->valid())) { result.ok = true; return result; }

    const std::string indexKey = recognitionCacheKey(result.publisher);
    QuickIndex* index = nullptr;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        auto it = gIndexes.find(indexKey);
        result.cacheHit = it != gIndexes.end();
        if (it == gIndexes.end()) {
            std::vector<RegistryCard> cards;
            if (!loadRegistry(result.publisher, cards, result.error)) return result;
            it = gIndexes.emplace(indexKey, buildIndex(std::move(cards))).first;
        }
        index = &it->second;
    }
    result.registryRecords = index->cards.size();

    const RecognitionHints hints = makeHints(ocrText);
    const auto ocrTokens = significantTokens(normalizedOCR);
    std::unordered_map<std::size_t, CandidateHit> hitsByOffset;

    // Direct port of the iOS quick-index ordering: name first, then year narrowing,
    // then printed set/collector evidence, then exact names, then token fallback.
    for (const CandidateHit& hit : nameFirstCandidateHits(*index, hints)) {
        const auto it = hitsByOffset.find(hit.offset);
        if (it == hitsByOffset.end() || hit.bonus > it->second.bonus) hitsByOffset[hit.offset] = hit;
        if (hitsByOffset.size() >= 80) break;
    }

    if (!hints.setCode.empty() && !hints.year.empty() && !hints.collectorNumber.empty()) {
        const std::string k = key({hints.setCode, hints.year, hints.collectorNumber});
        remember(hitsByOffset, lookup(index->setYearCollectorOffsets, k), "set+year+collector", 0.68,
                 "set=" + hints.setCode + " year=" + hints.year + " number=" + hints.collectorNumber);
    }
    if (!hints.setCode.empty() && !hints.collectorNumber.empty()) {
        const std::string k = key({hints.setCode, hints.collectorNumber});
        remember(hitsByOffset, lookup(index->setCollectorOffsets, k), "set+collector", 0.58,
                 "set=" + hints.setCode + " number=" + hints.collectorNumber);
    }
    if (!hints.normalizedLikelyName.empty() && !hints.year.empty()) {
        const std::string k = key({hints.normalizedLikelyName, hints.year});
        remember(hitsByOffset, lookup(index->nameYearOffsets, k), "name+year", 0.48,
                 "name=" + hints.normalizedLikelyName + " year=" + hints.year);
    }
    for (std::size_t i = 0; i < hints.normalizedExactNameCandidates.size() && i < 8; ++i) {
        const std::string& name = hints.normalizedExactNameCandidates[i];
        remember(hitsByOffset, lookup(index->nameOffsets, name), name == hints.normalizedLikelyName ? "name" : "name-candidate",
                 name == hints.normalizedLikelyName ? 0.42 : 0.36, "name=" + name);
    }

    if (hitsByOffset.empty()) {
        std::unordered_map<std::size_t, double> votes;
        std::unordered_map<std::size_t, std::size_t> rarity;
        for (std::size_t i = 0; i < hints.nameTokens.size() && i < 8; ++i) {
            const auto* offsets = lookup(index->nameTokenOffsets, hints.nameTokens[i]);
            if (!offsets) continue;
            std::size_t count = 0;
            for (std::size_t offset : *offsets) {
                votes[offset] += 1.0;
                const auto rit = rarity.find(offset);
                rarity[offset] = rit == rarity.end() ? offsets->size() : std::min(rit->second, offsets->size());
                if (++count >= 220) break;
            }
        }
        std::vector<std::pair<std::size_t, double>> voted(votes.begin(), votes.end());
        std::sort(voted.begin(), voted.end(), [&](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return rarity[a.first] < rarity[b.first];
        });
        for (std::size_t i = 0; i < voted.size() && i < 120; ++i) {
            const std::size_t offset = voted[i].first;
            const double vote = voted[i].second;
            const std::size_t r = rarity[offset];
            if (vote < 1.5 && r > 24) continue;
            const double bonus = 0.18 + std::min(0.22, vote * 0.08) + (r <= 12 ? 0.08 : 0.0);
            std::ostringstream detail; detail << "votes=" << vote << " rarity=" << r;
            hitsByOffset[offset] = {offset, "name-token", bonus, detail.str()};
        }
    }

    result.candidatePool = hitsByOffset.size();
    std::vector<CandidateHit> sortedHits;
    sortedHits.reserve(hitsByOffset.size());
    for (const auto& pair : hitsByOffset) sortedHits.push_back(pair.second);
    std::sort(sortedHits.begin(), sortedHits.end(), [](const CandidateHit& a, const CandidateHit& b) {
        if (a.bonus != b.bonus) return a.bonus > b.bonus;
        return a.offset < b.offset;
    });
    if (sortedHits.size() > 180) sortedHits.resize(180);

    for (const CandidateHit& hit : sortedHits) {
        if (hit.offset >= index->cards.size()) continue;
        const RegistryCard& card = index->cards[hit.offset];
        // Keep candidate generation and scoring in this class so Desktop executes the
        // same hint interpretation and score policy as CardRecognitionIndex.swift.
        // The old helper reparsed OCR independently and, critically, used a different
        // set-code grammar; that made the candidate pool iOS-like but the final ranking
        // diverge again.
        const LocalScore ranked = scoreRecordLikeIOS(card, normalizedOCR, ocrTokens, hints);
        double score = ranked.score + hit.bonus;
        std::string reason = ranked.reason;
        if (!hit.mode.empty()) reason += (reason.empty() ? "" : ", ") + hit.mode;
        if (!hit.detail.empty()) reason += (reason.empty() ? "" : ", ") + hit.detail;
        // Copyright OCR commonly contains a range such as "1993-2009". The card's
        // release year is valid evidence if it matches ANY extracted year; using only
        // the first year incorrectly favored/tied unrelated printings.
        if (!card.year.empty() &&
            std::find(hints.years.begin(), hints.years.end(), card.year) != hints.years.end()) {
            score += 0.22;
            reason += (reason.empty() ? "" : ", ") + std::string("year exact");
        }
        if (score <= 0.12) continue;
        result.candidates.push_back({card.uci, card.name, card.setName, card.setCode, card.year,
                                     card.collector, score, reason});
    }


    // Port of CardRecognitionIndex.swift mergeImageSignatureScores().
    if (imageSignature && imageSignature->valid()) {
        ImageSignatureIndex* sigIndex = nullptr;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            const std::string sigKey = imageSignatureCacheKey(result.publisher);
            auto it = gImageSignatureIndexes.find(sigKey);
            if (it == gImageSignatureIndexes.end())
                it = gImageSignatureIndexes.emplace(sigKey, loadImageSignatureIndex(result.publisher)).first;
            sigIndex = &it->second;
        }

        std::unordered_map<std::string, std::size_t> candidateByUCI;
        for (std::size_t i = 0; i < result.candidates.size(); ++i) candidateByUCI[result.candidates[i].uci] = i;
        const bool restrictToExisting = !candidateByUCI.empty() && hints.hasStrongNameSignal;
        struct Rescue { double score = 0.0; std::string reason; int distance = 9999; };
        std::unordered_map<std::string, Rescue> rescues;
        std::size_t checked = 0, compared = 0;

        auto consider = [&](const CompactImageSignature& sig) {
            ++checked;
            const int distance = signatureDistance(*imageSignature, sig);
            if (distance >= 9999) return;
            ++compared;
            double imageScore = imageScoreForDistance(distance);
            const double cd = colorDistance(imageSignature->avgRGB, sig.avgRGB);
            if (cd >= 0.0) {
                if (cd <= 24) imageScore += 0.14;
                else if (cd <= 36) imageScore += 0.07;
                else if (cd >= 55) imageScore -= 0.24;
                else if (cd >= 44) imageScore -= 0.13;
            }
            if (restrictToExisting) imageScore *= 0.75;
            if (imageScore <= 0.05) return;

            const auto existing = candidateByUCI.find(sig.uci);
            if (existing != candidateByUCI.end()) {
                auto& candidate = result.candidates[existing->second];
                candidate.score += imageScore;
                std::ostringstream why;
                why << candidate.reason << ", image-signature dist=" << distance;
                if (cd >= 0.0) why << " color=" << cd;
                candidate.reason = why.str();
            } else if (!restrictToExisting && distance <= 22) {
                std::ostringstream why;
                why << "image-signature-rescue dist=" << distance;
                if (cd >= 0.0) why << " color=" << cd;
                auto it = rescues.find(sig.uci);
                if (it == rescues.end() || imageScore > it->second.score)
                    rescues[sig.uci] = {imageScore, why.str(), distance};
            }
        };

        if (restrictToExisting) {
            for (const auto& pair : candidateByUCI) {
                const auto by = sigIndex->byUCI.find(pair.first);
                if (by == sigIndex->byUCI.end()) continue;
                for (std::size_t sigOffset : by->second) if (sigOffset < sigIndex->signatures.size()) consider(sigIndex->signatures[sigOffset]);
            }
        } else {
            for (const auto& sig : sigIndex->signatures) consider(sig);
        }

        if (!restrictToExisting && !rescues.empty()) {
            struct RescueCard { CinterForgeCardRecognitionCandidate candidate; int imageDistance; };
            std::vector<RescueCard> loaded;
            std::vector<std::pair<std::string, Rescue>> best(rescues.begin(), rescues.end());
            std::sort(best.begin(), best.end(), [](const auto& a, const auto& b) {
                if (a.second.score != b.second.score) return a.second.score > b.second.score;
                return a.second.distance < b.second.distance;
            });
            if (best.size() > 64) best.resize(64);
            for (const auto& pair : best) {
                const auto cardIt = index->registryIDOffsets.find(pair.first);
                if (cardIt == index->registryIDOffsets.end() || cardIt->second >= index->cards.size()) continue;
                const RegistryCard& card = index->cards[cardIt->second];
                const LocalScore nameScore = scoreRecordLikeIOS(card, normalizedOCR, ocrTokens, hints);
                double total = pair.second.score + std::min(0.32, nameScore.score);
                std::string reason = pair.second.reason;
                if (!card.year.empty() && std::find(hints.years.begin(), hints.years.end(), card.year) != hints.years.end()) {
                    total += 0.16;
                    reason += ", year exact";
                }
                if (total > 0.20) {
                    loaded.push_back({{card.uci, card.name, card.setName, card.setCode, card.year, card.collector, total, reason},
                                      pair.second.distance});
                }
            }
            std::sort(loaded.begin(), loaded.end(), [](const RescueCard& a, const RescueCard& b) {
                if (a.candidate.score != b.candidate.score) return a.candidate.score > b.candidate.score;
                return a.imageDistance < b.imageDistance;
            });
            if (loaded.size() > 24) loaded.resize(24);
            std::unordered_set<std::string> existing;
            for (const auto& candidate : result.candidates) existing.insert(candidate.uci);
            for (const auto& item : loaded) {
                if (!existing.insert(item.candidate.uci).second) continue;
                result.candidates.push_back(item.candidate);
                if (result.candidates.size() >= static_cast<std::size_t>(std::max(limit * 2, 20))) break;
            }
        }
        printf("[CinterForgeCardRecognitionIndex] image signature candidates publisher=%s cached=%zu checked=%zu compared=%zu textCandidates=%zu rescue=%zu\n",
               result.publisher.c_str(), sigIndex->signatures.size(), checked, compared, candidateByUCI.size(), rescues.size());
    }

    std::sort(result.candidates.begin(), result.candidates.end(), [](const auto& a, const auto& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.name != b.name) return a.name < b.name;
        const int leftCollector = [&]() { try { return std::stoi(a.collectorNumber); } catch (...) { return std::numeric_limits<int>::max(); } }();
        const int rightCollector = [&]() { try { return std::stoi(b.collectorNumber); } catch (...) { return std::numeric_limits<int>::max(); } }();
        if (leftCollector != rightCollector) return leftCollector < rightCollector;
        return a.setName < b.setName;
    });
    if (static_cast<int>(result.candidates.size()) > limit) result.candidates.resize(static_cast<std::size_t>(limit));
    result.ok = true;
    return result;
}

CinterForgeCardRecognitionResult CinterForgeCardRecognitionIndex::RecognizeFiles(
    const std::string& publisher,
    const std::string& registryCsvPath,
    const std::string& imageSignatureJsonlPath,
    const std::string& ocrText,
    int limit,
    const CinterForgeCardImageSignature* imageSignature) {
    ScopedRecognitionFiles scoped(registryCsvPath, imageSignatureJsonlPath);
    return Recognize(publisher, ocrText, limit, imageSignature);
}

bool CinterForgeCardRecognitionIndex::PrepareFiles(
    const std::string& publisherInput,
    const std::string& registryCsvPath,
    const std::string& imageSignatureJsonlPath,
    std::string& error) {
    ScopedRecognitionFiles scoped(registryCsvPath, imageSignatureJsonlPath);
    std::string publisher = publisherInput;
    std::transform(publisher.begin(), publisher.end(), publisher.begin(),
                   [](unsigned char ch){ return static_cast<char>(std::toupper(ch)); });
    const std::string indexKey = recognitionCacheKey(publisher);
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gIndexes.find(indexKey);
    if (it == gIndexes.end()) {
        std::vector<RegistryCard> cards;
        if (!loadRegistry(publisher, cards, error)) return false;
        gIndexes.emplace(indexKey, buildIndex(std::move(cards)));
    }
    if (!imageSignatureJsonlPath.empty()) {
        const std::string sigKey = imageSignatureCacheKey(publisher);
        if (gImageSignatureIndexes.find(sigKey) == gImageSignatureIndexes.end())
            gImageSignatureIndexes.emplace(sigKey, loadImageSignatureIndex(publisher));
    }
    return true;
}

void CinterForgeCardRecognitionIndex::Clear() {
    std::lock_guard<std::mutex> lock(gMutex);
    gIndexes.clear();
    gImageSignatureIndexes.clear();
}
