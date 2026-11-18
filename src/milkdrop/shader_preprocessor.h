#pragma once
// Bounded, in-memory HLSL preprocessor. No filesystem access or external
// commands. Unsupported directives/operators are errors, not silent skips.
#include <cctype>
#include <charconv>
#include <cstdint>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace milkdrop_shader::preprocessor {
inline bool first(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c=='_'; }
inline bool rest(char c) { return first(c) || std::isdigit(static_cast<unsigned char>(c)); }
inline bool space(char c) { return std::isspace(static_cast<unsigned char>(c)); }
inline std::string trim(std::string_view s) {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return std::string(s);
}
inline bool name(std::string_view s) {
    if (s.empty() || !first(s.front())) return false;
    for (char c:s) if (!rest(c)) return false;
    return true;
}
inline std::string readName(std::string_view s, std::size_t& i) {
    auto start=i;
    if (i<s.size() && first(s[i])) { ++i; while (i<s.size() && rest(s[i])) ++i; }
    return std::string(s.substr(start,i-start));
}
struct Macro { bool function=false; std::vector<std::string> args; std::string body; };
using Macros=std::map<std::string,Macro>;
inline bool expand(std::string_view s,const Macros& macros,std::string& out,std::string& error,
                   std::set<std::string> stack,unsigned& budget,unsigned recursion=0) {
    if (recursion>24 || stack.size()>24) { error="macro nesting limit"; return false; }
    for (std::size_t i=0;i<s.size();) {
        if (out.size()>128*1024) { error="expanded shader exceeds 128 KiB"; return false; }
        if (!first(s[i])) {
            // Consume a whole pp-number so e/E/f suffixes aren't macro names.
            if (std::isdigit(static_cast<unsigned char>(s[i])) || (s[i]=='.' && i+1<s.size() && std::isdigit(static_cast<unsigned char>(s[i+1])))) {
                auto start=i++;
                while (i<s.size() && (rest(s[i]) || s[i]=='.' || ((s[i]=='+'||s[i]=='-') && (s[i-1]=='e'||s[i-1]=='E')))) ++i;
                out+=s.substr(start,i-start);
            } else out+=s[i++];
        } else {
            const auto id=readName(s,i);
            const auto it=macros.find(id);
            if (it==macros.end()) { out+=id; continue; }
            const auto& m=it->second;
            auto j=i; while (j<s.size() && space(s[j])) ++j;
            if (m.function && (j==s.size() || s[j]!='(')) { out+=id; continue; }
            if (stack.contains(id) || budget==0) { error="recursive or excessive macro expansion: "+id; return false; }
            --budget;
            std::string body=m.body;
            if (m.function) {
                std::vector<std::string> values;
                auto start=++j; unsigned nesting=0;
                for (;j<s.size();++j) {
                    if (s[j]=='(') ++nesting;
                    else if (s[j]==')' && nesting) --nesting;
                    else if (!nesting && (s[j]==',' || s[j]==')')) {
                        auto value=trim(s.substr(start,j-start));
                        if (s[j]==',' || !value.empty() || !values.empty() || !m.args.empty()) values.push_back(value);
                        start=j+1;
                        if (s[j]==')') break;
                    }
                }
                if (j==s.size() || values.size()!=m.args.size()) { error="macro argument mismatch: "+id; return false; }
                i=j+1;
                std::map<std::string,std::string> args;
                for (std::size_t k=0;k<values.size();++k) {
                    std::string value;
                    if (!expand(values[k],macros,value,error,stack,budget,recursion+1)) return false;
                    args.emplace(m.args[k],std::move(value));
                }
                std::string replaced;
                for (std::size_t k=0;k<body.size();) {
                    if (!first(body[k])) {
                        if (std::isdigit(static_cast<unsigned char>(body[k])) || (body[k]=='.' && k+1<body.size() && std::isdigit(static_cast<unsigned char>(body[k+1])))) {
                            const auto begin=k++;
                            while (k<body.size() && (rest(body[k]) || body[k]=='.' || ((body[k]=='+'||body[k]=='-') && (body[k-1]=='e'||body[k-1]=='E')))) ++k;
                            replaced+=body.substr(begin,k-begin);
                        } else replaced+=body[k++];
                        continue;
                    }
                    const auto token=readName(body,k);
                    auto a=args.find(token);
                    if (a!=args.end()) replaced+=" "+a->second+" "; else replaced+=token;
                }
                body=std::move(replaced);
            }
            auto next=stack; next.insert(id);
            std::string value;
            if (!expand(body,macros,value,error,std::move(next),budget,recursion+1)) return false;
            out+=" "+value+" ";
        }
        if (out.size()>128*1024) { error="expanded shader exceeds 128 KiB"; return false; }
    }
    if (out.size()>128*1024) { error="expanded shader exceeds 128 KiB"; return false; }
    return true;
}
// A limited integer condition grammar: defined, literals, undefined names
// (zero), parentheses, unary !/+/-, comparisons and logical operators.
// Arithmetic, bitwise and ternary expressions are deliberately rejected.
class Condition {
    std::string_view s; std::size_t i=0; bool ok=true; unsigned depth=0;
    void skip() { while (i<s.size() && space(s[i])) ++i; }
    bool eat(std::string_view token) { skip(); if (s.substr(i).starts_with(token)) { i+=token.size(); return true; } return false; }
    std::int64_t atom() {
        skip();
        if (++depth>64) { ok=false; --depth; return 0; }
        std::int64_t v=0;
        if (eat("(")) { v=logicalOr(); if (!eat(")")) ok=false; }
        else if (eat("!")) v=!atom();
        else if (eat("+")) v=atom();
        else if (eat("-")) v=-atom();
        else if (i<s.size() && first(s[i])) { readName(s,i); }
        else {
            auto start=i;
            while (i<s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
            const auto r=std::from_chars(s.data()+start,s.data()+i,v);
            // Exclude INT64_MIN so unary minus cannot overflow.
            if (r.ec!=std::errc{} || start==i || i-start>18 || (i-start>1 && s[start]=='0')) { ok=false; v=0; }
        }
        --depth; return v;
    }
    std::int64_t relation() { auto v=atom(); for (;;) {
        if (eat("<=")) v=v<=atom(); else if (eat(">=")) v=v>=atom();
        else if (eat("<")) v=v<atom(); else if (eat(">")) v=v>atom(); else return v;
    } }
    std::int64_t equality() { auto v=relation(); for (;;) {
        if (eat("==")) v=v==relation(); else if (eat("!=")) v=v!=relation(); else return v;
    } }
    std::int64_t logicalAnd() { auto v=equality(); while(eat("&&")) { auto r=equality(); v=v&&r; } return v; }
    std::int64_t logicalOr() { auto v=logicalAnd(); while(eat("||")) { auto r=logicalAnd(); v=v||r; } return v; }
public:
    explicit Condition(std::string_view input):s(input) {}
    bool eval(bool& value) { value=logicalOr()!=0; skip(); return ok && i==s.size(); }
};
inline bool condition(std::string_view s,const Macros& macros,bool& result,std::string& error,unsigned& budget) {
    std::string replaced;
    for (std::size_t i=0;i<s.size();) {
        if (!first(s[i])) { replaced+=s[i++]; continue; }
        const auto id=readName(s,i);
        if (id!="defined") { replaced+=id; continue; }
        while(i<s.size() && space(s[i])) ++i;
        const bool paren=i<s.size() && s[i]=='(';
        if (paren) ++i;
        while(i<s.size() && space(s[i])) ++i;
        const auto key=readName(s,i);
        while(i<s.size() && space(s[i])) ++i;
        if (key.empty() || (paren && (i==s.size() || s[i++]!=')'))) { error="invalid defined expression"; return false; }
        replaced+=macros.contains(key)?" 1 ":" 0 ";
    }
    std::string expanded;
    if (!expand(replaced,macros,expanded,error,{},budget)) return false;
    if (!Condition(expanded).eval(result)) { error="unsupported or invalid #if expression"; return false; }
    return true;
}
inline bool process(std::string_view input,std::string& output,std::string& error) {
    Macros macros;
    struct Branch { bool parent, taken, active, seenElse; };
    std::vector<Branch> branches;
    unsigned budget=4096;
    std::istringstream stream{std::string(input)};
    std::string line, pending;
    const auto flush=[&]() {
        if (!expand(pending,macros,output,error,{},budget)) return false;
        pending.clear(); return true;
    };
    while (std::getline(stream,line)) {
        while (!line.empty() && line.back()=='\r') line.pop_back();
        while (!line.empty() && line.back()=='\\') {
            line.pop_back(); std::string more;
            if (!std::getline(stream,more)) { error="unterminated line continuation"; return false; }
            if (!more.empty() && more.back()=='\r') more.pop_back();
            line+=more;
        }
        const auto text=trim(line);
        const bool active=branches.empty() || branches.back().active;
        if (text.empty() || text.front()!='#') {
            if (active) pending+=line+"\n";
            else pending+='\n';
            continue;
        }
        if (!flush()) return false;
        std::size_t i=1; while(i<text.size() && space(text[i])) ++i;
        const auto directive=readName(text,i); const auto arg=trim(std::string_view(text).substr(i));
        if (directive=="if" || directive=="ifdef" || directive=="ifndef") {
            if (branches.size()==32) { error="preprocessor nesting limit"; return false; }
            bool selected=false;
            if (active) {
                if (directive=="if") { if (!condition(arg,macros,selected,error,budget)) return false; }
                else { if(!name(arg)) { error="invalid #ifdef/#ifndef"; return false; } selected=macros.contains(arg)==(directive=="ifdef"); }
            }
            branches.push_back({active,selected,active&&selected,false});
        } else if (directive=="elif" || directive=="else" || directive=="endif") {
            if (branches.empty()) { error="unmatched #"+directive; return false; }
            auto& b=branches.back();
            if (directive=="endif") { if(!arg.empty()) { error="unexpected #endif argument"; return false; } branches.pop_back(); }
            else {
                if (b.seenElse) { error="directive after #else"; return false; }
                bool selected=false;
                if (directive=="else") { if(!arg.empty()) { error="unexpected #else argument"; return false; } b.seenElse=true; selected=true; }
                else if (b.parent && !b.taken && !condition(arg,macros,selected,error,budget)) return false;
                b.active=b.parent && !b.taken && selected; b.taken=b.taken||selected;
            }
        } else if (active && directive=="define") {
            std::size_t k=0; auto id=readName(arg,k); Macro m;
            if (id.empty() || id=="defined" || id.starts_with("md_")) { error="invalid macro name"; return false; }
            if (k<arg.size() && arg[k]=='(') {
                m.function=true; auto end=arg.find(')',++k);
                if(end==std::string::npos) { error="unterminated macro parameter list"; return false; }
                auto params=trim(std::string_view(arg).substr(k,end-k));
                while(!params.empty()) {
                    auto comma=params.find(','); auto param=trim(std::string_view(params).substr(0,comma));
                    if(!name(param) || m.args.size()==16 || std::set<std::string>(m.args.begin(),m.args.end()).contains(param)) { error="invalid macro parameter"; return false; }
                    m.args.push_back(param);
                    if(comma==std::string::npos) break;
                    params=trim(std::string_view(params).substr(comma+1));
                    if(params.empty()) { error="empty macro parameter"; return false; }
                }
                k=end+1;
            }
            m.body=trim(std::string_view(arg).substr(k));
            if(m.body.find('#')!=std::string::npos || m.body.find('"')!=std::string::npos || m.body.find('\'')!=std::string::npos) { error="unsupported macro replacement"; return false; }
            if(macros.size()>=128 && !macros.contains(id)) { error="macro count limit"; return false; }
            macros[id]=std::move(m);
        } else if (active && directive=="undef") {
            if(!name(arg)) { error="invalid #undef"; return false; } macros.erase(arg);
        } else if (active) { error="unsupported shader directive: #"+directive; return false; }
        output+='\n';
        if(output.size()>128*1024) { error="expanded shader exceeds 128 KiB"; return false; }
    }
    if (!flush()) return false;
    if(!branches.empty()) { error="unterminated preprocessor conditional"; return false; }
    return true;
}
} // namespace milkdrop_shader::preprocessor
