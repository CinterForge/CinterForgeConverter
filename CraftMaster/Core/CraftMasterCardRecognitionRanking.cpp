#include "CraftMaster/Core/CraftMasterCardRecognitionRanking.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <regex>
#include <set>
#include <sstream>
#include <vector>

namespace {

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

std::set<std::string> significantTokens(const std::string& text) {
    static const std::set<std::string> stop = {
        "the","and","or","a","an","of","to","for","with","this","that",
        "card","cards","creature","spell","you","your"
    };
    std::set<std::string> result;
    std::istringstream in(normalize(text));
    std::string token;
    while (in >> token) if (token.size() >= 3 && !stop.count(token)) result.insert(token);
    return result;
}

std::vector<std::string> nonemptyLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const auto first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos) continue;
        const auto last = line.find_last_not_of(" \t\r");
        lines.push_back(line.substr(first, last-first+1));
    }
    return lines;
}

bool containsYear(const std::string& s) {
    static const std::regex re("\\b(?:19[3-9][0-9]|20[0-9]{2})\\b", std::regex::icase);
    return std::regex_search(s, re);
}

std::string usableTitlePrefix(std::string value) {
    static const std::regex typeRe("\\b(?:legendary\\s+)?(?:artifact|battle|basic|creature|enchantment|instant|kindred|land|planeswalker|sorcery|spell|trap|monster|trainer|energy|pokemon|pok.mon)\\b", std::regex::icase);
    std::smatch m;
    if (std::regex_search(value, m, typeRe) && m.position() > 0) value = value.substr(0, static_cast<size_t>(m.position()));
    value = std::regex_replace(value, std::regex("[—_\\-]{2,}.*$"), " ");
    value = std::regex_replace(value, std::regex("\\s+[0-9WUBRGCX/{}()|]+\\s*$", std::regex::icase), " ");
    const auto first=value.find_first_not_of(" \t"); if(first==std::string::npos) return {};
    const auto last=value.find_last_not_of(" \t"); return value.substr(first,last-first+1);
}

std::vector<std::string> exactNameCandidates(const std::string& ocrText) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    const auto lines = nonemptyLines(ocrText);
    auto add=[&](const std::string& raw){
        std::string title=usableTitlePrefix(raw), n=normalize(title);
        if(n.size()<3 || seen.count(n)) return;
        static const std::set<std::string> reject={"creature","instant","sorcery","land","spell","trap","monster","trainer","energy"};
        if(reject.count(n) || containsYear(raw) || std::regex_search(raw,std::regex("\\b[0-9]{1,4}\\s*/\\s*[0-9]{1,4}\\b"))) return;
        seen.insert(n); out.push_back(n);
    };
    for(size_t i=0;i<lines.size() && i<8;++i) add(lines[i]);
    if(out.empty()) for(const auto& line:lines) add(line);
    if(out.size()>16) out.resize(16);
    return out;
}

std::string collectorHint(const std::string& ocrText) {
    static const std::regex re("\\b([0-9]{1,4})\\s*/\\s*([0-9]{2,4})\\s*[A-Z]?\\b");
    auto lines=nonemptyLines(ocrText);
    for(auto it=lines.rbegin();it!=lines.rend();++it){
        std::smatch m; if(!std::regex_search(*it,m,re)) continue;
        int denominator=std::atoi(m[2].str().c_str()); if(denominator<20) continue;
        std::string n=m[1].str(); auto p=n.find_first_not_of('0'); return p==std::string::npos?"0":n.substr(p);
    }
    return {};
}

std::string setHint(const std::string& ocrText) {
    static const std::regex re("\\b([A-Z0-9]{2,6})\\s*(?:EN|FR|DE|ES|IT|PT|JA|KO|RU|ZH)\\b",std::regex::icase);
    std::smatch m; return std::regex_search(ocrText,m,re)?normalize(m[1].str()):std::string();
}

std::string numeric(const std::string& s){ std::string d; for(unsigned char c:s) if(std::isdigit(c)) d.push_back((char)c); auto p=d.find_first_not_of('0'); return d.empty()?std::string():(p==std::string::npos?"0":d.substr(p)); }

void appendReason(std::vector<std::string>& reasons,const char* s){ reasons.emplace_back(s); }

}

MCCardRecognitionScore MCScoreCardRecognitionRecord(const MCCardRecognitionRecordView& record,const std::string& ocrText) {
    const std::string normalizedOCR=normalize(ocrText), normalizedName=normalize(record.name);
    const auto ocrTokens=significantTokens(normalizedOCR);
    const auto exactNames=exactNameCandidates(ocrText);
    const std::string likelyName=exactNames.empty()?std::string():exactNames.front();
    const auto likelyTokens=significantTokens(likelyName);
    const std::string hintCollector=collectorHint(ocrText), hintSet=setHint(ocrText);
    double score=0.0; std::vector<std::string> reasons;

    if(!normalizedName.empty()) {
        if(!likelyName.empty() && normalizedName==likelyName) { score+=0.78; appendReason(reasons,"exact name"); }
        else if(normalizedOCR.find(normalizedName)!=std::string::npos) {
            const auto recordTokens=significantTokens(normalizedName);
            if(likelyTokens.size()>=2 && recordTokens.size()<likelyTokens.size()) { score+=0.22; appendReason(reasons,"partial name"); }
            else { score+=0.62; appendReason(reasons,"name"); }
        } else {
            const auto nameTokens=significantTokens(normalizedName);
            size_t overlap=0; for(const auto&t:nameTokens) if(ocrTokens.count(t)) ++overlap;
            if(!nameTokens.empty() && overlap) { score+=0.45*(double)overlap/(double)nameTokens.size(); appendReason(reasons,"name tokens"); }
        }
    }

    const auto typeTokens=significantTokens(record.typeLine); size_t typeOverlap=0; for(const auto&t:typeTokens) if(ocrTokens.count(t)) ++typeOverlap;
    if(typeOverlap){ score+=std::min(0.16,(double)typeOverlap*0.04); appendReason(reasons,"type"); }

    const std::string collector=normalize(record.collectorNumber);
    if(!collector.empty() && normalizedOCR.find(collector)!=std::string::npos){ score+=0.18; appendReason(reasons,"collector"); }
    if(!hintCollector.empty() && numeric(record.collectorNumber)==hintCollector){ score+=0.26; appendReason(reasons,"collector exact"); }

    const std::string setCode=normalize(record.setCode);
    if(!setCode.empty() && normalizedOCR.find(setCode)!=std::string::npos){ score+=0.14; appendReason(reasons,"set"); }
    if(!hintSet.empty() && setCode==hintSet){ score+=0.28; appendReason(reasons,"set exact"); }

    const auto ruleTokens=significantTokens(record.oracleText); size_t ruleOverlap=0; for(const auto&t:ruleTokens) if(ocrTokens.count(t)) ++ruleOverlap;
    if(ruleOverlap){ score+=std::min(0.12,(double)ruleOverlap*0.015); appendReason(reasons,"rules"); }

    if(!hintSet.empty() && !hintCollector.empty()) {
        const bool exact=(setCode==hintSet && numeric(record.collectorNumber)==hintCollector);
        if(!exact){ score=std::min(score,0.56); appendReason(reasons,"not exact set/collector"); }
    }
    if(record.lang.empty() || normalize(record.lang)=="en") score+=0.02;

    std::ostringstream reason; for(size_t i=0;i<reasons.size();++i){ if(i) reason<<", "; reason<<reasons[i]; }
    return {score, reasons.empty()?"OCR text":reason.str()};
}

extern "C" double MCScoreCardRecognitionRecordC(const char* name,const char* setCode,const char* collectorNumber,const char* typeLine,const char* oracleText,const char* lang,const char* ocrText,char* reasonBuffer,int reasonBufferSize) {
    MCCardRecognitionRecordView record{name?name:"",setCode?setCode:"",collectorNumber?collectorNumber:"",typeLine?typeLine:"",oracleText?oracleText:"",lang?lang:""};
    const auto result=MCScoreCardRecognitionRecord(record,ocrText?ocrText:"");
    if(reasonBuffer && reasonBufferSize>0){ std::strncpy(reasonBuffer,result.reason.c_str(),(size_t)reasonBufferSize-1); reasonBuffer[reasonBufferSize-1]='\0'; }
    return result.score;
}
