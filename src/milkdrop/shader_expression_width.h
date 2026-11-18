#pragma once

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <regex>
#include <string>
#include <vector>

namespace milkdrop_shader {

// Width and scalar kind of already token-validated GLSL expressions. Unknown
// types (including matrices) are deliberately left to the existing translator.
struct ExpressionType {
    unsigned width=0;
    char kind=0; // f: float, i: signed integer, b: bool, m: transposed matrix
    unsigned columns=0; // HLSL column count for matrices
};
inline ExpressionType expressionType(const std::string& s) {
    if(s=="float") return {1,'f'};
    if(s=="int") return {1,'i'};
    if(s=="bool") return {1,'b'};
    if(s.size()==4 && s.starts_with("vec") && s.back()>='2' && s.back()<='4') return {unsigned(s.back()-'0'),'f'};
    if(s.size()==5 && s.starts_with("ivec") && s.back()>='2' && s.back()<='4') return {unsigned(s.back()-'0'),'i'};
    if(s.size()==5 && s.starts_with("bvec") && s.back()>='2' && s.back()<='4') return {unsigned(s.back()-'0'),'b'};
    if(s.size()==6 && s.starts_with("mat") && s[4]=='x' && s[3]>='2' && s[3]<='4' && s[5]>='2' && s[5]<='4') return {unsigned(s[3]-'0'),'m',unsigned(s[5]-'0')};
    return {};
}
inline std::string expressionTypeName(ExpressionType t) {
    if(t.width==1) return t.kind=='i'?"int":t.kind=='b'?"bool":"float";
    return std::string(t.kind=='i'?"ivec":t.kind=='b'?"bvec":"vec")+std::to_string(t.width);
}
inline ExpressionType commonExpressionType(ExpressionType a, ExpressionType b) {
    if(!a.width || !b.width || a.kind=='m' || b.kind=='m') return {};
    return {a.width==1 || b.width==1?std::max(a.width,b.width):std::min(a.width,b.width),
            a.kind=='f'||b.kind=='f'?'f':'i'};
}

// Preserve text for expressions that already match GLSL. For mixed-width
// arithmetic, narrow the longer vector at the actual operator, not at the
// final assignment (where it would be too late). This is a bounded parser of
// the existing expression subset, not a new HLSL lexer or a matrix type checker.
inline void lowerExpressionWidths(std::string& source, const std::map<std::string,ExpressionType>& types, bool condition=false) {
    struct Token { std::string text; std::size_t begin,end; };
    struct Node { std::string text; ExpressionType type; std::size_t begin=0,end=0; };
    static const std::regex token(R"([A-Za-z_][A-Za-z_0-9]*|(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?|==|!=|<=|>=|&&|\|\||[^\s])");
    std::vector<Token> tokens;
    for(auto i=std::sregex_iterator(source.begin(),source.end(),token);i!=std::sregex_iterator{};++i)
        tokens.push_back({i->str(),std::size_t(i->position()),std::size_t(i->position()+i->length())});
    if(tokens.empty() || tokens.size()>4096) return;
    std::size_t pos=0; unsigned depth=0; bool ok=true;
    const auto peek=[&](){return pos<tokens.size()?tokens[pos].text:std::string{};};
    const auto take=[&](const std::string& s){if(peek()!=s) return false; ++pos;return true;};
    const auto require=[&](const std::string& s){if(!take(s))ok=false;};
    const auto between=[&](std::size_t a,std::size_t b){return source.substr(a,b-a);};
    const auto prec=[](const std::string& op){
        if(op=="||")return 1;
        if(op=="&&")return 2;
        if(op=="=="||op=="!=")return 3;
        if(op=="<"||op==">"||op=="<="||op==">=")return 4;
        if(op=="+"||op=="-")return 5;
        if(op=="*"||op=="/"||op=="%")return 6;
        return 0;
    };
    const auto lookup=[&](const std::string& name)->ExpressionType {
        if(auto i=types.find(name);i!=types.end()) return i->second;
        if(name.starts_with("texsize_")||name=="texsize")return {4,'f'};
        if(name.starts_with("sampler_"))return {1,'i'};
        return {};
    };
    const auto convert=[&](Node& x, ExpressionType t, bool broadcast=false){
        const auto w=x.type.width==1&&!broadcast?1u:t.width;
        if(x.type.width!=w || x.type.kind!=t.kind) {
            x.text=expressionTypeName({w,t.kind})+"("+x.text+")";
            x.type={w,t.kind};
        }
    };
    const auto callType=[&](const std::string& name,const std::vector<Node>& a)->ExpressionType {
        if(auto t=expressionType(name);t.width)return t;
        if(auto t=lookup(name);t.width)return t;
        if(name=="md_tex2D"||name=="md_tex3D")return {4,'f'};
        if(name=="md_GetPixel"||name=="md_GetBlur1"||name=="md_GetBlur2"||name=="md_GetBlur3"||name=="cross")return {3,'f'};
        if(name=="md_lum"||name=="dot"||name=="length"||name=="distance")return {1,'f'};
        if(a.empty())return {};
        if(name=="md_mul"&&a.size()==2) {
            const auto x=a[0].type,y=a[1].type;
            if(x.kind=='m'&&y.kind=='m')return {x.width,'m',y.columns};
            if(x.kind=='m'&&y.width==1)return x;
            if(y.kind=='m'&&x.width==1)return y;
            if(x.kind=='m'&&y.width>1)return {x.width,'f'};
            if(y.kind=='m'&&x.width>1)return {y.columns,'f'};
            if(x.width>1&&y.width>1)return {1,'f'};
            return commonExpressionType(x,y);
        }
        static const std::string unary="|sin|cos|tan|asin|acos|abs|sqrt|exp|exp2|log|log2|floor|ceil|round|fract|normalize|sign|inversesqrt|md_saturate|";
        static const std::string multi="|atan|min|max|md_min|md_max|clamp|md_lerp|mix|md_pow|md_fmod|mod|step|smoothstep|reflect|";
        if(unary.find("|"+name+"|")!=std::string::npos)return a[0].type;
        if(multi.find("|"+name+"|")!=std::string::npos) {
            auto t=a[0].type;for(unsigned i=1;i<a.size();++i)t=commonExpressionType(t,a[i].type);return t;
        }
        return {};
    };
    std::function<Node(int)> parse;
    std::function<Node()> unary;
    unary=[&]()->Node {
        if(++depth>64||pos>=tokens.size()){ok=false;--depth;return {};}
        const auto first=tokens[pos++]; Node n{first.text,{},first.begin,first.end};
        if(first.text=="+"||first.text=="-"||first.text=="!") {
            auto x=unary();if(!ok){--depth;return {};}n.text+=between(n.end,x.begin)+x.text;n.end=x.end;n.type=x.type;
            if(first.text=="!" && x.type.width && x.type.kind!='m') {
                convert(x,{x.type.width,'b'},true);
                n.text=x.type.width==1?"!"+x.text:"not("+x.text+")";
                n.type={x.type.width,'b'};
            }
        } else if(first.text=="(") {
            auto x=parse(1);
            while(ok&&take(",")) { // Parenthesized comma operator (not argument separators).
                auto y=parse(1); x={x.text+between(x.end,y.begin)+y.text,y.type,x.begin,y.end};
            }
            require(")");if(!ok){--depth;return {};}
            n.text+=between(n.end,x.begin)+x.text+between(x.end,tokens[pos-1].end);n.end=tokens[pos-1].end;n.type=x.type;
        } else if(std::isdigit(static_cast<unsigned char>(first.text[0]))||first.text[0]=='.') {
            n.type={1,first.text.find_first_of(".eE")==std::string::npos?'i':'f'};
        } else if(first.text=="true"||first.text=="false")n.type={1,'b'};
        else n.type=lookup(first.text);
        while(ok) {
            if(take("(")) {
                const auto name=n.text;std::vector<Node> args;std::size_t end=n.end;
                if(peek()!=")") {do {args.push_back(parse(1));}while(ok&&take(","));}
                require(")");if(!ok)break;
                for(const auto& a:args){n.text+=between(end,a.begin)+a.text;end=a.end;}
                n.text+=between(end,tokens[pos-1].end);n.end=tokens[pos-1].end;n.type=callType(name,args);
            } else if(take("[")) {
                auto x=parse(1);require("]");if(!ok)break;
                n.text+=between(n.end,x.begin)+x.text+between(x.end,tokens[pos-1].end);n.end=tokens[pos-1].end;
                // Constant-array elements have their own width; other indexed
                // values are unknown here (matrix/vector distinction).
                if(!n.text.starts_with("md_array_")) {
                    if(n.type.kind=='m') n.type={n.type.columns,'f'};
                    else if(n.type.width>1)n.type={1,n.type.kind};
                    else n.type={};
                }
            } else if(take(".")) {
                if(pos>=tokens.size()){ok=false;break;}
                const auto member=tokens[pos++];n.text+=between(n.end,member.end);n.end=member.end;
                if(n.type.width)n.type.width=unsigned(member.text.size());
            } else break;
        }
        --depth;return n;
    };
    parse=[&](int minPrec)->Node {
        if(++depth>64){ok=false;--depth;return {};}
        auto a=unary();
        while(ok&&prec(peek())>=minPrec) {
            auto op=tokens[pos++];auto b=parse(prec(op.text)+1);if(!ok)break;
            auto t=commonExpressionType(a.type,b.type);
            const auto precedence=prec(op.text);
            if(precedence>=5&&t.width) {
                convert(a,t);convert(b,t);
            } else if(precedence>=5 && (a.type.kind=='m'||b.type.kind=='m')) {
                // Preserve matrix shape for surrounding mul() expressions;
                // matrix operators themselves remain in the existing subset.
                if(a.type.kind=='m' && b.type.width==1)t=a.type;
                else if(b.type.kind=='m' && a.type.width==1)t=b.type;
                else if(a.type.kind=='m' && b.type.kind=='m' && a.type.width==b.type.width && a.type.columns==b.type.columns)t=a.type;
            } else if(precedence>=3 && precedence<=4 && t.width) {
                if(a.type.kind=='b'&&b.type.kind=='b'&&(op.text=="=="||op.text=="!="))t.kind='b';
                convert(a,t,true);convert(b,t,true);
                if(t.width>1) {
                    std::string fn=op.text=="<"?"lessThan":op.text==">"?"greaterThan":op.text=="<="?"lessThanEqual":op.text==">="?"greaterThanEqual":op.text=="=="?"equal":"notEqual";
                    a={fn+"("+a.text+","+b.text+")",{t.width,'b'},a.begin,b.end};continue;
                }
                t={1,'b'};
            } else if(precedence<=2 && t.width && t.width==1) {
                convert(a,{1,'b'});convert(b,{1,'b'});t={1,'b'};
            } else if(precedence<5)t={};
            a={a.text+between(a.end,b.begin)+b.text,t,a.begin,b.end};
        }
        if(ok&&minPrec==1&&take("?")) {
            auto yes=parse(1);require(":");auto no=parse(1);
            if(ok) {
                auto t=commonExpressionType(yes.type,no.type);
                if(yes.type.kind=='b'&&no.type.kind=='b')t.kind='b';
                if(a.type.width==1&&a.type.kind!='m'&&a.type.width)convert(a,{1,'b'});
                if(t.width&&a.type.width==1){convert(yes,t,true);convert(no,t,true);}
                if(t.width&&a.type.width>1&&a.type.kind!='m') {
                    t.width=t.width==1?a.type.width:std::min(t.width,a.type.width);
                    convert(a,{t.width,'b'},true);convert(yes,t,true);convert(no,t,true);
                    if(t.width>1&&t.kind!='b') {a={"mix("+no.text+","+yes.text+","+a.text+")",t,a.begin,no.end};--depth;return a;}
                }
                a={a.text+between(a.end,yes.begin)+yes.text+between(yes.end,no.begin)+no.text,t,a.begin,no.end};
            }
        }
        --depth;return a;
    };
    auto result=parse(1);
    if(condition&&result.type.width&&result.type.kind!='m'&&(result.type.kind!='b'||result.type.width!=1)) {
        // Legacy scalar control-flow takes the first component on truncation.
        result.text="bool("+result.text+")";
    }
    if(ok&&pos==tokens.size())source=between(0,result.begin)+result.text+between(result.end,source.size());
}
} // namespace milkdrop_shader
