#pragma once

// Deliberately bounded MilkDrop 2 shader_body -> Vulkan GLSL translator.
// The subset is explicit: no source strings are executed as host code, and
// unsupported HLSL is rejected instead of silently changing visual meaning.
#include "milkdrop/external_texture.h"
#include "milkdrop/pixel_shader_noise_math.h"
#include "milkdrop/shader_preprocessor.h"
#include "milkdrop/shader_expression_width.h"
#include <algorithm>
#include <cctype>
#include <functional>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace milkdrop_shader {

enum class Stage { Warp, Composite };

struct Translation {
    bool supported = false;
    std::string glsl;
    std::string error;
    std::vector<ExternalTexture> textures;
    int maxBlurLevel = 0; // 0 = none; 1/2/3 = highest GetBlur function used
};

inline std::string trim(std::string_view text) {
    const auto a = text.find_first_not_of(" \t\r\n");
    if (a == std::string_view::npos) return {};
    return std::string(text.substr(a, text.find_last_not_of(" \t\r\n") - a + 1));
}

inline std::string stripComments(std::string_view input) {
    std::string output;
    output.reserve(input.size());
    bool line = false, block = false;
    for (std::size_t i = 0; i < input.size(); ++i) {
        const char a = input[i], b = i + 1 < input.size() ? input[i + 1] : '\0';
        if (line) { if (a == '\n') { line = false; output += '\n'; } continue; }
        if (block) { if (a == '*' && b == '/') { block = false; ++i; } else if (a == '\n') output += '\n'; continue; }
        if (a == '/' && b == '/') { line = true; ++i; continue; }
        if (a == '/' && b == '*') { block = true; output += ' '; ++i; continue; }
        output += a;
    }
    return output;
}

inline bool identifierStart(unsigned char c) { return std::isalpha(c) || c == '_'; }
inline bool identifierRest(unsigned char c) { return std::isalnum(c) || c == '_'; }

// Store HLSL R-by-C matrices as GLSL C-row, R-column matrices (the
// transpose). HLSL's row-ordered constructor and m[row][column] then map
// directly to GLSL's column-ordered constructor and indexing. mul() reverses
// the operands to compensate for this representation.
inline std::string matrixType(unsigned rows, unsigned cols) {
    return "mat" + std::to_string(rows) + "x" + std::to_string(cols);
}
inline std::string scalarType(const std::string& type) {
    if (type.starts_with("double")) {
        const auto suffix=type.substr(6);
        if (suffix.empty() || (suffix.size()==1 && suffix[0]>='1' && suffix[0]<='4'))
            return scalarType("float"+suffix);
        return {};
    }
    if (type.size() == 8 && type.starts_with("float") &&
        type[5] >= '2' && type[5] <= '4' && type[6] == 'x' && type[7] >= '2' && type[7] <= '4')
        return matrixType(type[5] - '0', type[7] - '0');
    if (type.size() == 7 && type.starts_with("half") && type[4] >= '2' &&
        type[4] <= '4' && type[5] == 'x' && type[6] >= '2' && type[6] <= '4')
        return matrixType(type[4] - '0', type[6] - '0');
    if (type == "float" || type == "half" || type == "float1" || type == "half1") return "float";
    if (type == "bool" || type == "int" || type == "int1") return type == "int1" ? "int" : type;
    if (type == "int2" || type == "int3" || type == "int4") return "ivec" + type.substr(3);
    if (type == "float2" || type == "half2") return "vec2";
    if (type == "float3" || type == "half3") return "vec3";
    if (type == "float4" || type == "half4") return "vec4";
    return {};
}

inline bool validName(const std::string& s) {
    if (s.empty() || !identifierStart(static_cast<unsigned char>(s[0]))) return false;
    return std::all_of(s.begin() + 1, s.end(), [](unsigned char c) { return identifierRest(c); });
}

// q inputs are copies of the frame's EEL state, writable only in the
// current invocation. Never write back to the UBO or to another stage.
inline bool validShaderQ(std::string_view name) {
    if (name.size()<2 || name.size()>3 || name[0]!='q' || name[1]<'1' || name[1]>'9') return false;
    if (name.size()==2) return true;
    return name[2]>='0' && name[2]<='9' && (name[1]-'0')*10+(name[2]-'0')<=32;
}
inline unsigned mutableInputWidth(std::string_view name) {
    if (validShaderQ(name) || name=="rad" || name=="ang") return 1;
    if (name=="rand_preset" || name=="rand_frame" ||
        (name.size()==3 && name.starts_with("_q") && name[2]>='a' && name[2]<='h')) return 4;
    if (name=="uv") return 2;
    if (name=="ret" || name=="hue_shader") return 3;
    return 0;
}

inline unsigned shaderVectorWidth(std::string_view type) {
    if (type.starts_with("double")) {
        const auto suffix=type.substr(6);
        if (suffix.empty()) return 1;
        if (suffix.size()==1 && suffix[0]>='1' && suffix[0]<='4') return suffix[0]-'0';
        return 0;
    }
    if (type == "int" || type == "int1") return 1;
    if (type == "int2" || type == "int3" || type == "int4") return type[3]-'0';
    if (type == "float" || type == "half" || type == "float1" || type == "half1") return 1;
    if (type == "float2" || type == "half2") return 2;
    if (type == "float3" || type == "half3") return 3;
    if (type == "float4" || type == "half4") return 4;
    return 0;
}

inline bool writableShaderTarget(std::string_view name, std::string_view member,
                                 const std::map<std::string, unsigned>& locals,
                                 std::string& target, std::string& error) {
    unsigned width = 0;
    if (auto it = locals.find(std::string(name)); it != locals.end()) width = it->second;
    else if (const auto inputWidth=mutableInputWidth(name)) width=inputWidth;
    else {
        error = "shader target is read-only or undeclared: " + std::string(name);
        return false;
    }
    if (!member.empty()) {
        if (width <= 1 || member.size() > width) {
            error = "invalid component target width: " + std::string(name) + "." + std::string(member);
            return false;
        }
        // GLSL disallows mixing xyzw and rgba masks or duplicating a
        // component in an assignment (e.g. ret.rg and ret.rr differ).
        const auto xyzw = std::string_view("xyzw");
        const auto rgba = std::string_view("rgba");
        const bool coordinates = xyzw.find(member.front()) != std::string_view::npos;
        const auto alphabet = coordinates ? xyzw : rgba;
        unsigned used = 0;
        for (const char ch : member) {
            const auto index = alphabet.find(ch);
            if (index == std::string_view::npos || index >= width ||
                (used & (1u << index)) != 0u) {
                error = "unsupported writable component mask: " + std::string(name) + "." + std::string(member);
                return false;
            }
            used |= 1u << index;
        }
    }
    target = std::string(name);
    if (!member.empty()) target += "." + std::string(member);
    return true;
}

// GLSL has no floating-point % operator. Lower it at multiplicative
// precedence, preserving nesting, calls, swizzles, unary signs and ternaries.
// Run only on already validated expressions containing a floating remainder.
inline bool lowerFloatRemainder(std::string& expression, std::string& error) {
    static const std::regex token(R"([A-Za-z_][A-Za-z_0-9]*|(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?|==|!=|<=|>=|&&|\|\||[^\s])");
    std::vector<std::string> tokens;
    for (auto i=std::sregex_iterator(expression.begin(),expression.end(),token); i!=std::sregex_iterator{}; ++i)
        tokens.push_back(i->str());
    if (tokens.size()>4096) { error="remainder expression token limit exceeded"; return false; }
    std::size_t pos=0;
    unsigned depth=0;
    bool ok=true;
    const auto peek=[&]() -> std::string { return pos<tokens.size()?tokens[pos]:""; };
    const auto take=[&](std::string_view value) { if(peek()!=value) return false; ++pos; return true; };
    const auto require=[&](std::string_view value) { if(!take(value)) ok=false; };
    const auto precedence=[](std::string_view op) {
        if(op=="||") return 1;
        if(op=="&&") return 2;
        if(op=="==" || op=="!=") return 3;
        if(op=="<" || op==">" || op=="<=" || op==">=") return 4;
        if(op=="+" || op=="-") return 5;
        if(op=="*" || op=="/" || op=="%") return 6;
        return 0;
    };
    std::function<std::string(int)> parse;
    std::function<std::string()> unary;
    unary=[&]() -> std::string {
        if(++depth>64) { ok=false; --depth; return {}; }
        std::string value, op=peek();
        if(op=="+" || op=="-" || op=="!") { ++pos; value="("+op+unary()+")"; }
        else {
            if(take("(")) { value="("+parse(1)+")"; require(")"); }
            else if(!op.empty() && (identifierStart(op[0]) || std::isdigit(static_cast<unsigned char>(op[0])) || (op.size()>1 && op[0]=='.'))) { value=op; ++pos; }
            else ok=false;
            while(ok) {
                if(take("(")) {
                    value+="(";
                    if(!take(")")) {
                        value+=parse(1);
                        while(ok && take(",")) value+=","+parse(1);
                        require(")");
                    }
                    value+=")";
                } else if(take("[")) { value+="["+parse(1)+"]"; require("]"); }
                else if(take(".")) {
                    const auto member=peek();
                    if(member.empty() || !identifierStart(member[0])) { ok=false; break; }
                    value+="."+member; ++pos;
                } else break;
            }
        }
        --depth;
        return value;
    };
    parse=[&](int minPrecedence) -> std::string {
        if(++depth>64) { ok=false; --depth; return {}; }
        auto lhs=unary();
        while(ok) {
            const auto op=peek(); const auto prec=precedence(op);
            if(prec<minPrecedence) break;
            ++pos;
            const auto rhs=parse(prec+1);
            lhs=op=="%" ? "md_fmod("+lhs+","+rhs+")" : "("+lhs+op+rhs+")";
        }
        if(ok && minPrecedence==1 && take("?")) {
            const auto yes=parse(1); require(":"); const auto no=parse(1);
            lhs="("+lhs+"?"+yes+":"+no+")";
        }
        --depth;
        return lhs;
    };
    auto lowered=parse(1);
    if(!ok || pos!=tokens.size()) { error="unsupported floating remainder expression"; return false; }
    expression=std::move(lowered);
    return true;
}

// Token-wise conversion/validation ensures unsupported constructs cannot leak
// through into user-generated GLSL. Every identifier must be a known input,
// function, swizzle or previously declared local. Only a small math subset is
// promised; GLSL compiler validation is still required at runtime.
inline bool translateExpression(std::string_view source, const std::set<std::string>& locals,
                                std::string& result, std::string& error,
                                const std::set<std::string>& external = {}, bool helperScope = false, bool integerLiterals = false,
                                const std::map<std::string,std::string>& aliases = {}) {
    static const std::set<std::string> allowed{
        "ret", "uv", "uv_orig", "rad", "ang", "time", "pi", "hue_shader",
        "fps", "frame", "aspect", "pixelsx", "pixelsy",
        "bass", "mid", "treb", "vol", "bass_att", "mid_att", "treb_att", "vol_att",
        "true", "false",
        "sampler_main", "sampler_fw_main", "sampler_fc_main",
        "sampler_pw_main", "sampler_pc_main", "texsize",
        "sampler_blur1", "sampler_blur2", "sampler_blur3",
        "rand_frame", "rand_preset", "progress", "roam_cos", "roam_sin", "slow_roam_cos", "slow_roam_sin",
        "_qa", "_qb", "_qc", "_qd", "_qe", "_qf", "_qg", "_qh",
        "mul", "transpose", "cross", "lum", "rsqrt",
        "rot_s1", "rot_s2", "rot_s3", "rot_s4",
        "rot_d1", "rot_d2", "rot_d3", "rot_d4",
        "rot_f1", "rot_f2", "rot_f3", "rot_f4",
        "rot_vf1", "rot_vf2", "rot_vf3", "rot_vf4",
        "rot_uf1", "rot_uf2", "rot_uf3", "rot_uf4",
        "rot_rand1", "rot_rand2", "rot_rand3", "rot_rand4",
        "GetBlur1", "GetBlur2", "GetBlur3", "GetPixel", "GetMain", "tex2d", "tex3d",
        "blur1_min", "blur1_max", "blur2_min", "blur2_max",
        "blur3_min", "blur3_max", "blur1_edge_darken",
        "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "abs", "sqrt",
        "pow", "exp", "exp2", "log", "log2", "floor", "ceil", "round",
        "min", "max", "clamp", "saturate", "frac", "fract", "lerp", "mix",
        "step", "smoothstep", "dot", "length", "normalize", "distance",
        "reflect", "sign", "fmod", "mod", "tex2D", "tex3D", "float", "float2",
        "float3", "float4", "half", "half2", "half3", "half4", "bool"};
    result.clear();
    bool swizzleNext = false;
    int parentheses = 0;
    bool containsMainSample = false;
    for (std::size_t i = 0; i < source.size();) {
        const unsigned char c = static_cast<unsigned char>(source[i]);
        if (std::isspace(c)) { result.push_back(' '); ++i; continue; }
        if (identifierStart(c)) {
            const std::size_t begin = i++;
            while (i < source.size() && identifierRest(static_cast<unsigned char>(source[i]))) ++i;
            const auto name = std::string(source.substr(begin, i - begin));
            if (swizzleNext) {
                if (name.empty() || name.size() > 4 ||
                    !std::all_of(name.begin(), name.end(), [](char x) {
                        return std::string_view("xyzwrgba").find(x) != std::string_view::npos;
                    })) { error = "unsupported member access: " + name; return false; }
                swizzleNext = false;
                result += name;
                continue;
            } else if (auto alias=aliases.find(name); alias!=aliases.end()) {
                result += alias->second;
                continue;
            } else if (helperScope && name == "ret") {
                error = "ret is only available in shader_body"; return false;
            } else if (!allowed.contains(name) && !external.contains(name) && !locals.contains(name) && !validShaderQ(name) && scalarType(name).empty()) {
                error = "unsupported shader identifier: " + name;
                return false;
            }
            if (external.contains("md_array:"+name)) result += "md_array_"+name;
            else if (name == "tex2D" || name == "tex2d") { result += "md_tex2D"; containsMainSample = true; }
            else if (name == "tex3D" || name == "tex3d") result += "md_tex3D";
            else if (name == "GetPixel" || name == "GetMain") result += "md_GetPixel";
            else if (name == "GetBlur1" || name == "GetBlur2" || name == "GetBlur3")
                result += "md_" + name;
            else if (name == "lerp") result += "md_lerp";
            else if (name == "mul") result += "md_mul";
            else if (name == "lum") result += "md_lum";
            else if (name == "pow") result += "md_pow";
            else if (name == "max" || name == "min") result += "md_" + name;
            else if (name == "rsqrt") result += "inversesqrt";
            else if (name == "frac") result += "fract";
            else if (name == "saturate") result += "md_saturate";
            else if (name == "atan2") result += "atan";
            else if (name == "fmod") result += "md_fmod";
            else if (!scalarType(name).empty()) result += scalarType(name);
            else result += name;
            continue;
        }
        if (std::isdigit(c) || (c == '.' && i + 1 < source.size() &&
                                 std::isdigit(static_cast<unsigned char>(source[i + 1])))) {
            // The default MilkDrop shader profile promotes bare decimal
            // constants before floating arithmetic (float(1/5) is too late).
            // Explicit integer targets and simple integer conditions keep
            // integer tokens; literal matrix indices are handled separately.
            const std::size_t begin = i;
            while (i < source.size() && std::isdigit(static_cast<unsigned char>(source[i]))) ++i;
            if (i < source.size() && source[i] == '.') {
                ++i;
                while (i < source.size() && std::isdigit(static_cast<unsigned char>(source[i]))) ++i;
            }
            if (i < source.size() && (source[i] == 'e' || source[i] == 'E')) {
                ++i;
                if (i < source.size() && (source[i] == '+' || source[i] == '-')) ++i;
                while (i < source.size() && std::isdigit(static_cast<unsigned char>(source[i]))) ++i;
            }
            const auto literal = source.substr(begin, i - begin);
            result.append(literal);
            const bool floatSuffix = i < source.size() && (source[i] == 'f' || source[i] == 'F');
            if ((!integerLiterals || floatSuffix) && literal.find_first_of(".eE") == std::string_view::npos) result += ".0";
            if (i < source.size() && (source[i] == 'f' || source[i] == 'F')) ++i;
            continue;
        }
        if (c == '(') { ++parentheses; result += '('; ++i; continue; }
        if (c == ')') {
            if (--parentheses < 0) { error = "unbalanced parentheses"; return false; }
            result += ')'; ++i; continue;
        }
        // Preserve literal vector/matrix reads, plus fixed constant-array
        // reads with a local index. No mutable or unbounded arrays.
        if (c == '[') {
            auto end = source.find(']', i + 1);
            if (end == std::string_view::npos) { error = "unterminated shader index"; return false; }
            const auto index = trim(source.substr(i + 1, end - i - 1));
            std::size_t last=i;
            while(last>0 && std::isspace(static_cast<unsigned char>(source[last-1]))) --last;
            auto first=last;
            while(first>0 && identifierRest(static_cast<unsigned char>(source[first-1]))) --first;
            const std::string base(source.substr(first,last-first));
            const bool array=external.contains("md_array:"+base) && !locals.contains(base);
            const bool literal=!index.empty() && index.size()<=3 && std::all_of(index.begin(),index.end(),[](unsigned char x){return std::isdigit(x);});
            unsigned limit=4;
            if(array) {
                const std::string prefix="md_array_count:"+base+":";
                auto it=external.lower_bound(prefix);
                if(it==external.end() || !it->starts_with(prefix)) { error="missing array extent"; return false; }
                limit=unsigned(std::stoul(it->substr(prefix.size())));
            }
            if (literal) {
                const auto n=unsigned(std::stoul(index));
                if(n>=limit) { error="shader index outside supported range"; return false; }
                result+='['+std::to_string(n)+']';
            } else if(array && validName(index) && locals.contains(index)) {
                const auto alias=aliases.find(index);
                result+="[clamp(int("+(alias==aliases.end()?index:alias->second)+"),0,"+std::to_string(limit-1)+")]";
            } else { error="shader index must be a literal or a constant-array local index"; return false; }
            i = end + 1; continue;
        }
        if (c == '.' ) { swizzleNext = true; result += '.'; ++i; continue; }
        if (c == '%') { result += '%'; ++i; continue; }
        if ((c == '+' || c == '-') && i + 1 < source.size() && source[i+1] == c) {
            error = "increment/decrement requires a standalone statement"; return false;
        }
        if (std::string_view("+-*/,?:<>=!&|").find(static_cast<char>(c)) != std::string_view::npos) {
            if ((c == '&' || c == '|') &&
                (i + 1 >= source.size() || source[i + 1] != c)) {
                error = "only && and || are supported"; return false;
            }
            if (c == '&' || c == '|') {
                result.push_back(static_cast<char>(c)); ++i;
            }
            // A bare assignment is never a valid expression.
            if (c == '=' && (i + 1 >= source.size() || source[i+1] != '=') &&
                (i == 0 || std::string_view("!<>=").find(source[i-1]) == std::string_view::npos)) {
                error = "assignment inside shader expression"; return false;
            }
            result.push_back(static_cast<char>(c)); ++i; continue;
        }
        error = "unsupported shader expression punctuation";
        return false;
    }
    if (parentheses || swizzleNext) { error = "incomplete shader expression"; return false; }
    // A shader can be a constant; this flag is only here to prevent unused warnings.
    (void)containsMainSample;
    if (!integerLiterals && result.find('%')!=std::string::npos)
        return lowerFloatRemainder(result,error);
    return true;
}

// HLSL allows implicit scalar expansion and vector truncation at typed
// assignment sites. GLSL constructors implement both, taking the leading
// components when narrowing. Do not invent missing components or coerce
// matrix expressions here (the HLSL/GLSL scalar-matrix rules differ).
inline std::string coerceShaderValue(unsigned width, const std::string& value) {
    if (width == 1) return "float(" + value + ")";
    if (width >= 2 && width <= 4) return "vec" + std::to_string(width) + "(" + value + ")";
    return value;
}

inline std::string matrixAndIntrinsicHelpers() {
    std::string out = R"GLSL(
float md_mul(float a, float b) { return a*b; }
float md_lum(vec3 c) { return dot(c, vec3(0.32, 0.49, 0.29)); }
float md_lerp(float a, float b, float t) { return mix(a,b,t); }
float md_pow(float a, float b) { return pow(a,b); }
)GLSL";
    const auto fn = [&](const std::string& result, const std::string& name,
                        const std::string& a, const std::string& b, const std::string& expression) {
        out += result + " " + name + "(" + a + " a, " + b + " b) { return " + expression + "; }\n";
    };
    out += "float md_lum(vec2 c) { return dot(c, vec2(0.32, 0.49)); }\n";
    out += "float md_lum(vec4 c) { return md_lum(c.rgb); }\n";
    out += "float md_lum(float c) { return md_lum(vec3(c)); }\n";
    const auto widthType=[](unsigned w){return w==1?std::string("float"):"vec"+std::to_string(w);};
    const auto commonWidth=[](unsigned a,unsigned b){return a==1||b==1?std::max(a,b):std::min(a,b);};
    for(unsigned a=1;a<=4;++a) for(unsigned b=1;b<=4;++b) {
        const auto w=commonWidth(a,b); const auto v=widthType(w);
        for(const auto* op : {"min","max"})
            fn(v,std::string("md_")+op,widthType(a),widthType(b),std::string(op)+"("+v+"(a),"+v+"(b))");
        if(a>1 && b>1 && a!=b) {
            fn(v,"md_pow",widthType(a),widthType(b),"pow("+v+"(a),"+v+"(b))");
            fn(v,"md_fmod",widthType(a),widthType(b),"md_fmod("+v+"(a),"+v+"(b))");
        }
        // Exact integer overloads preserve values beyond float's exact range.
        // Mixed int/float calls resolve to the explicit mixed overloads.
        for(char ka : {'i','f'}) for(char kb : {'i','f'}) {
            if(ka=='f' && kb=='f') continue;
            const char k=ka=='f'||kb=='f'?'f':'i';
            const auto result=expressionTypeName({w,k});
            for(const auto* op : {"min","max"})
                fn(result,std::string("md_")+op,expressionTypeName({a,ka}),expressionTypeName({b,kb}),
                   std::string(op)+"("+result+"(a),"+result+"(b))");
        }
        for(unsigned c=1;c<=4;++c) {
            const unsigned widest=std::max({a,b,c});
            if((a==1||a==widest)&&(b==1||b==widest)&&(c==1||c==widest))continue;
            const auto t=widthType(commonWidth(w,c));
            out+=t+" md_lerp("+widthType(a)+" a, "+widthType(b)+" b, "+widthType(c)+" t) { return mix("+t+"(a),"+t+"(b),"+t+"(t)); }\n";
        }
    }
    for (unsigned r = 2; r <= 4; ++r) {
        const auto v = "vec" + std::to_string(r);
        fn("float", "md_mul", v, v, "dot(a,b)");
        fn(v, "md_mul", "float", v, "a*b");
        fn(v, "md_mul", v, "float", "a*b");
        fn(v, "md_pow", v, v, "pow(a,b)");
        fn(v, "md_pow", v, "float", "pow(a," + v + "(b))");
        fn(v, "md_pow", "float", v, "pow(" + v + "(a),b)");
        for (const auto& a : {std::string("float"), v})
            for (const auto& b : {std::string("float"), v})
                for (const auto& t : {std::string("float"), v}) {
                    if (a == "float" && b == "float" && t == "float") continue;
                    out += v + " md_lerp(" + a + " a, " + b + " b, " + t +
                           " t) { return mix(" + v + "(a)," + v + "(b),t); }\n";
                }
        for (unsigned c = 2; c <= 4; ++c) {
            const auto w = "vec" + std::to_string(c);
            const auto m = matrixType(r,c);
            fn(w, "md_mul", v, m, "b*a");
            fn(v, "md_mul", m, w, "b*a");
            fn(m, "md_mul", "float", m, "a*b");
            fn(m, "md_mul", m, "float", "a*b");
            for (unsigned k = 2; k <= 4; ++k)
                fn(matrixType(r,k), "md_mul", m, matrixType(c,k), "b*a");
        }
    }
    return out;
}

// Split only commas at declarator depth zero; constructor/function arguments
// and literal indices stay part of their initializer expression.
inline std::vector<std::string> numericDeclarators(const std::string& text) {
    static const std::regex prefix(R"(^\s*((?:const\s+)?(?:(?:float|half)(?:1|[234](?:x[234])?)?|double[1-4]?)|(?:const\s+)?(?:bool|int[1-4]?))\s+([\s\S]+)$)");
    std::smatch match;
    if (!std::regex_match(text,match,prefix)) return {};
    const auto type=match[1].str(), items=match[2].str();
    std::vector<std::string> result;
    int depth=0; std::size_t start=0;
    for (std::size_t i=0;i<=items.size();++i) {
        if (i<items.size() && (items[i]=='(' || items[i]=='[')) ++depth;
        if (i<items.size() && (items[i]==')' || items[i]==']')) --depth;
        if (i==items.size() || (items[i]==',' && depth==0)) {
            result.push_back(type+" "+trim(items.substr(start,i-start)));
            start=i+1;
        }
    }
    return result;
}

// HLSL permits a flat row-major brace initializer. Our transposed
// matrix representation uses the same scalar order in GLSL constructors.
// Split only at top-level commas; reject nested aggregates for now.
inline std::vector<std::string> flatInitializer(std::string_view text) {
    std::vector<std::string> items;
    int depth=0; std::size_t start=0;
    for (std::size_t i=0;i<=text.size();++i) {
        if (i<text.size()) {
            if (text[i]=='(') ++depth;
            else if (text[i]==')') --depth;
            else if (text[i]=='{' || text[i]=='}' || text[i]==';') return {};
            if (depth<0) return {};
        }
        if (i==text.size() || (text[i]==',' && depth==0)) {
            const auto item=trim(text.substr(start,i-start));
            if (item.empty()) return {};
            items.push_back(item); start=i+1;
        }
    }
    return depth==0?items:std::vector<std::string>{};
}
inline bool lowerMatrixInitializers(std::string& source, std::string& error) {
    static const std::regex start(R"(\b((?:float|half)([234])x([234]))\s+([A-Za-z_][A-Za-z_0-9]*)\s*=\s*\{)");
    std::string out; std::size_t cursor=0;
    std::smatch match;
    while (std::regex_search(source.cbegin()+cursor,source.cend(),match,start)) {
        const auto at=cursor+std::size_t(match.position());
        const auto begin=at+std::size_t(match.length());
        const auto end=source.find('}',begin);
        if (end==std::string::npos) { error="unterminated matrix initializer"; return false; }
        const auto items=flatInitializer(std::string_view(source).substr(begin,end-begin));
        if (items.size()!=unsigned((match[2].str()[0]-'0')*(match[3].str()[0]-'0'))) {
            error="matrix initializer requires exactly rows*columns scalar values"; return false;
        }
        out+=source.substr(cursor,at-cursor)+match[1].str()+" "+match[4].str()+" = "+match[1].str()+"(";
        for (std::size_t i=0;i<items.size();++i) { if(i) out+=","; out+="float("+items[i]+")"; }
        out+=")"; cursor=end+1;
    }
    source=out+source.substr(cursor); return true;
}

inline Translation translate(Stage stage, std::string_view raw, bool mesh = false) {
    Translation t;
    if (raw.size() > 32 * 1024) { t.error = "shader exceeds 32 KiB per-stage limit"; return t; }
    std::string source;
    if (!preprocessor::process("#define M_PI 3.14159265359\n#define M_PI_2 6.28318530718\n#define M_INV_PI_2 0.159154943091895\n" + stripComments(raw), source, t.error)) return t;
    if (!lowerMatrixInitializers(source,t.error)) return t;
    if (stage == Stage::Warp && std::regex_search(source, std::regex(R"(\bhue_shader\b)"))) {
        t.error = "hue_shader is only available in composite shaders"; return t;
    }
    // Enforce the dimension of built-in noise samplers before GLSL generation.
    // Without this guard tex2D(volume) could silently sample the main texture
    // via md_tex2D's fallback branch, changing the preset's meaning.
    std::map<std::string, bool> samplerDimensions;
    {
        const std::regex textureCall(R"(\b(tex2D|tex3D|tex2d|tex3d)\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*,)");
        const std::regex anyTextureCall(R"(\b(tex2D|tex3D|tex2d|tex3d)\s*\()");
        auto calls = std::sregex_iterator(source.begin(), source.end(), anyTextureCall);
        auto names = std::sregex_iterator(source.begin(), source.end(), textureCall);
        const auto count = std::distance(calls, std::sregex_iterator{});
        if (count != std::distance(names, std::sregex_iterator{})) {
            t.error = "texture lookup requires a named sampler argument"; return t;
        }
        for (auto it = names; it != std::sregex_iterator{}; ++it) {
            const auto fn = (*it)[1].str(), sampler = (*it)[2].str();
            const auto* builtin = sampler.starts_with("sampler_") ? noise::spec(externalTexture(sampler).name) : nullptr;
            const bool volume = builtin && builtin->volume();
            const bool wantsVolume = fn == "tex3D" || fn == "tex3d";
            auto [found, inserted] = samplerDimensions.try_emplace(sampler, wantsVolume);
            if (!inserted && found->second != wantsVolume) {
                t.error = "sampler used with inconsistent dimensions: " + sampler; return t;
            }
            std::string probe, ignored;
            if (wantsVolume && !volume && (builtin || translateExpression(sampler, {}, probe, ignored))) {
                t.error = "tex3D requires a volume sampler: " + sampler; return t;
            }
            if (!wantsVolume && volume) {
                t.error = "tex2D cannot sample a 3D noise volume: " + sampler;
                return t;
            }
        }
    }
    // MilkDrop permits declarations/functions before shader_body.
    const std::regex bodyKeyword(R"(\bshader_body\b)");
    std::smatch bodyMatch;
    const auto pos = std::regex_search(source, bodyMatch, bodyKeyword) ?
        static_cast<std::size_t>(bodyMatch.position()) : std::string::npos;
    if (pos == std::string::npos) {
        t.error = "missing shader_body"; return t;
    }
    // MilkDrop permits sampler and texture-size declarations before shader_body.
    // External 2D samplers receive explicit stage-local descriptor slots.
    struct Helper { std::string type, name, params; std::size_t start, end; };
    std::vector<Helper> helpers;
    std::vector<std::string> presetGlobals;
    std::string presetArrayDecls;
    const std::string prelude = source.substr(0, pos);
    std::set<std::string> external;
    std::map<std::string, unsigned> sizeSlots;
    std::set<std::string> declaredSizes;
    static const std::regex samplerDecl(R"(^(sampler|sampler2D|sampler3D)\s+(sampler_[A-Za-z0-9_]+)$)");
    static const std::regex sizeDecl(R"(^(?:float4|half4)\s+(texsize_[A-Za-z0-9_]+)$)");
    for (std::size_t start = 0; start < prelude.size();) {
        if (trim(prelude.substr(start)).empty()) break;
        const auto semi = prelude.find(';', start);
        const auto brace = prelude.find('{', start);
        std::smatch match;
        if (brace != std::string::npos && (semi == std::string::npos || brace < semi)) {
            static const std::regex signature(R"(^((?:(?:float|half)(?:1|[234](?:x[234])?)?|double[1-4]?)|bool|int[1-4]?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([\s\S]*)\)$)");
            const auto head = trim(prelude.substr(start,brace-start));
            static const std::regex arrayDecl(R"(^(?:static\s+)?const\s+((?:float|half)[1-4]?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\[([0-9]{1,3})\]\s*=$)");
            if (std::regex_match(head,match,arrayDecl)) {
                const auto type=scalarType(match[1].str()), name=match[2].str();
                const auto width=shaderVectorWidth(match[1].str());
                const auto count=unsigned(std::stoul(match[3].str()));
                const auto end=prelude.find('}',brace+1);
                std::string probe, ignored;
                if (count<1 || count>128 || end==std::string::npos || name.starts_with("md_") || name.starts_with("gl_") ||
                    name=="main" || name=="ubo" || name=="previousFrame" || name=="outColor" || name=="vUV" || name=="vUVOffset" || name=="vGlobalUV" || name=="vPolar" ||
                    translateExpression(name,{},probe,ignored,external)) {
                    t.error="invalid constant array declaration: "+name; return t;
                }
                const auto items=flatInitializer(std::string_view(prelude).substr(brace+1,end-brace-1));
                if (items.size()!=count*width || semi==std::string::npos || semi<end || !trim(prelude.substr(end+1,semi-end-1)).empty()) {
                    t.error="constant array requires exactly length*width scalar values: "+name; return t;
                }
                // Restrict initializers to numeric constant expressions, not
                // uniforms, functions, or arbitrary global GLSL operations.
                static const std::regex arithmetic(R"(^[0-9eEfF.\s+*/()\-]+$)");
                std::string values;
                for (unsigned j=0;j<count;++j) {
                    if(j) values+=",";
                    values+=type+"(";
                    for(unsigned k=0;k<width;++k) {
                        if(k) values+=",";
                        const auto& expr=items[j*width+k];
                        std::string value;
                        if (!std::regex_match(expr,arithmetic) || !translateExpression(expr,{},value,t.error)) {
                            t.error="unsupported constant array initializer: "+name; return t;
                        }
                        values+=value;
                    }
                    values+=")";
                }
                // Use a generated identifier to avoid GLSL reserved words.
                presetArrayDecls+="const "+type+" md_array_"+name+"["+std::to_string(count)+"] = "+type+"["+std::to_string(count)+"]("+values+");\n";
                external.insert(name); external.insert("md_array:"+name);
                external.insert("md_array_type:"+name+":"+type);
                external.insert("md_array_count:"+name+":"+std::to_string(count));
                start=semi+1; continue;
            }
            if (!std::regex_match(head,match,signature) || helpers.size()==32) {
                t.error="unsupported helper signature or limit"; return t;
            }
            auto end=brace+1; unsigned nesting=1;
            for (;end<prelude.size() && nesting;++end) {
                if (prelude[end]=='{') ++nesting;
                else if (prelude[end]=='}') --nesting;
            }
            if (nesting) { t.error="unterminated helper body"; return t; }
            helpers.push_back({match[1],match[2],match[3],brace+1,end});
            start=end; continue;
        }
        if (semi == std::string::npos) { t.error = "missing declaration semicolon"; return t; }
        const auto decl = trim(prelude.substr(start, semi-start));
        start = semi+1;
        if (decl.empty()) continue;
        if (std::regex_match(decl, match, samplerDecl)) {
            const auto kind=match[1].str(), name=match[2].str();
            if (kind!="sampler" && samplerDimensions.contains(name) &&
                samplerDimensions.at(name)!=(kind=="sampler3D")) {
                t.error="sampler declaration dimension mismatch: "+name; return t;
            }
            const auto* declaredNoise=noise::spec(externalTexture(name).name);
            if (kind!="sampler" && declaredNoise && declaredNoise->volume()!=(kind=="sampler3D")) {
                t.error="sampler declaration dimension mismatch: "+name; return t;
            }
            std::string probe, ignored;
            if (translateExpression(name, {}, probe, ignored)) {
                if (kind=="sampler3D") { t.error="3D declaration for 2D built-in: "+name; return t; }
                continue; // built-in
            }
            auto texture = externalTexture(name);
            const auto* builtin = noise::spec(texture.name);
            texture.volume = builtin ? builtin->volume() : (kind=="sampler3D" || (samplerDimensions.contains(name) && samplerDimensions.at(name)));
            if (texture.name.empty()) { t.error = "empty external texture name"; return t; }
            if (!external.insert(name).second) { t.error = "duplicate external sampler"; return t; }
            if (t.textures.size() == 64) {
                t.error = "external declaration limit exceeded"; return t;
            }
            sizeSlots.try_emplace(textureSizeName(texture), static_cast<unsigned>(t.textures.size()));
            t.textures.push_back(std::move(texture));
        } else if (std::regex_match(decl, match, sizeDecl)) {
            declaredSizes.insert(match[1].str());
        } else {
            // MilkDrop presets commonly declare scratch variables above
            // shader_body. They are per-invocation storage, not Vulkan uniforms.
            auto numeric = decl;
            if (numeric.starts_with("static ")) numeric=trim(numeric.substr(7));
            const auto items=numericDeclarators(numeric);
            if (items.empty() || presetGlobals.size()+items.size()>128) {
                t.error = "unsupported declarations before shader_body: " + decl.substr(0,80); return t;
            }
            presetGlobals.insert(presetGlobals.end(),items.begin(),items.end());
        }
    }
    // Built-in noise samplers and size uniforms do not require declarations.
    auto registerNoise = [&](const std::string& name) {
        auto texture = externalTexture(name);
        const auto* builtin = noise::spec(texture.name);
        if (!builtin || external.contains(name)) return;
        texture.volume = builtin->volume();
        external.insert(name);
        sizeSlots.try_emplace(textureSizeName(texture), static_cast<unsigned>(t.textures.size()));
        t.textures.push_back(std::move(texture));
    };
    for (const auto& [name, volume] : samplerDimensions) {
        if (name.starts_with("sampler_")) registerNoise(name);
    }
    for (const auto& builtin : noise::specs) {
        const std::string name(builtin.name), sizeName="texsize_"+name;
        if (std::regex_search(source, std::regex("\\b"+sizeName+"\\b"))) {
            if (!sizeSlots.contains(sizeName)) registerNoise("sampler_"+name);
            declaredSizes.insert(sizeName);
        }
    }
    for (const auto& name : declaredSizes) {
        std::string probe, ignored;
        if (translateExpression(name, {}, probe, ignored)) continue;
        if (!sizeSlots.contains(name)) { t.error = "texsize without matching sampler: " + name; return t; }
        external.insert(name);
    }
    // Ignore unused declarations: the original compiler optimizes these out.
    auto body = source.substr(pos);
    for (const auto& h : helpers) body += source.substr(h.start,h.end-h.start);
    for (const auto& decl : presetGlobals) body += "\n" + decl;
    const auto used = [&](const std::string& id) {
        return std::regex_search(body, std::regex("\\b" + id + "\\b"));
    };
    std::erase_if(t.textures, [&](const ExternalTexture& texture) {
        return !used(texture.sampler) && !used(textureSizeName(texture));
    });
    const auto diskCount = std::count_if(t.textures.begin(),t.textures.end(),
        [](const auto& texture){return !noise::spec(texture.name);});
    if (diskCount > 8 || t.textures.size() > kExternalTextureSlots) {
        t.error = "texture sampler limit exceeded (8 disk, 12 total)"; return t;
    }
    sizeSlots.clear();
    for (unsigned i = 0; i < t.textures.size(); ++i)
        sizeSlots.try_emplace(textureSizeName(t.textures[i]), i);
    const auto open = source.find('{', pos + 11);
    if (open == std::string::npos ||
        !trim(source.substr(pos + 11, open - (pos + 11))).empty()) {
        t.error = "expected shader_body { statements; }"; return t;
    }
    std::set<std::string> locals, constants, scopeNames;
    std::map<std::string,std::string> aliases;
    unsigned aliasSerial=0;
    const auto emittedName=[&](const std::string& name) {
        const auto it=aliases.find(name);
        return it==aliases.end()?name:it->second;
    };
    std::map<std::string, unsigned> localWidths;
    std::map<std::string, std::string> localTypes;
    bool usesLoops = false;
    unsigned loopDepth = 0;
    std::string glslStatements, glslHelpers, returnType;
    // Helpers are emitted in declaration order. Forward calls and recursion
    // are rejected by the identifier validator; no arbitrary GLSL injection.
    std::set<std::string> helperNames;
    bool hasReturn = false;
    // ECMAScript regex `.` excludes newlines. MilkDrop joins numbered shader
    // lines into one body, and valid HLSL expressions often span several lines.
    // Match their full RHS while the semicolon-aware parser still bounds it.
    static const std::regex declaration(R"(^\s*(?:(const)\s+)?((?:(?:float|half)(?:1|[234](?:x[234])?)?|double[1-4]?)|bool|int[1-4]?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*(?:=\s*([\s\S]+))?$)");
    static const std::regex assignment(R"(^\s*([A-Za-z_][A-Za-z0-9_]*)(?:\.([A-Za-z]{1,4}))?\s*(=|\+=|-=|\*=|/=)\s*([\s\S]+)$)");
    std::size_t cursor = open + 1, statementCount = 0;
    const auto skipWhitespace = [&]() {
        while (cursor < source.size() && std::isspace(static_cast<unsigned char>(source[cursor])))
            ++cursor;
    };
    const auto hasKeyword = [&](std::string_view word) {
        return source.compare(cursor, word.size(), word) == 0 &&
            (cursor + word.size() >= source.size() ||
             !identifierRest(static_cast<unsigned char>(source[cursor + word.size()])));
    };
    const auto coerceLocal = [&](const std::string& name, unsigned width, const std::string& value) {
        if (auto it=localTypes.find(name); it!=localTypes.end()) {
            if (it->second=="int" || it->second=="bool") return it->second+"("+value+")";
            if (it->second.starts_with("ivec"))
                return (width==1 ? "int" : "ivec"+std::to_string(width))+"("+value+")";
        }
        return coerceShaderValue(width,value);
    };
    std::map<std::string,ExpressionType> helperResultTypes;
    const auto translateTyped = [&](std::string_view expression, const std::set<std::string>& localNames,
                                    std::string& result, std::string& error,
                                    const std::set<std::string>& extra, bool helper, bool integer,
                                    const std::map<std::string,std::string>& names, bool condition=false) {
        if (!translateExpression(expression,localNames,result,error,extra,helper,integer,names)) return false;
        auto types=helperResultTypes;
        for (const auto* name : {"rad","ang","time","pi","fps","frame","pixelsx","pixelsy","bass","mid","treb","vol","bass_att","mid_att","treb_att","vol_att","progress","blur1_min","blur1_max","blur2_min","blur2_max","blur3_min","blur3_max","blur1_edge_darken"})
            types[name]={1,'f'};
        for (const auto* name : {"uv","uv_orig"}) types[name]={2,'f'};
        for (const auto* name : {"ret","hue_shader"}) types[name]={3,'f'};
        for (const auto* name : {"aspect","texsize","rand_preset","rand_frame","roam_cos","roam_sin","slow_roam_cos","slow_roam_sin","_qa","_qb","_qc","_qd","_qe","_qf","_qg","_qh"}) types[name]={4,'f'};
        for (unsigned i=1;i<=32;++i) types["q"+std::to_string(i)]={1,'f'};
        for (const auto& [name,type] : localTypes) types[emittedName(name)]=expressionType(type);
        for (const auto& entry : extra) if (entry.starts_with("md_array_type:")) {
            const auto colon=entry.find(':',14);
            if(colon!=std::string::npos)types["md_array_"+entry.substr(14,colon-14)]=expressionType(entry.substr(colon+1));
        }
        for (const auto* prefix : {"rot_s","rot_d","rot_f","rot_vf","rot_uf","rot_rand"})
            for(unsigned i=1;i<=4;++i)types[std::string(prefix)+std::to_string(i)]={4,'m',3};
        lowerExpressionWidths(result,types,condition);
        return true;
    };
    const auto isInt = [&](const std::string& name) {
        auto it=localTypes.find(name); return it!=localTypes.end() && it->second=="int";
    };
    // Preserve integer comparison/remainder semantics for conditions built
    // solely from integer locals and decimal integer literals. Mixed typed
    // subexpressions still need a full HLSL type checker.
    const auto integerCondition = [&](std::string_view expression) {
        bool hasInteger=false;
        for (std::size_t i=0;i<expression.size();) {
            const unsigned char c=expression[i];
            if (std::isspace(c)) { ++i; continue; }
            if (identifierStart(c)) {
                const auto begin=i++;
                while(i<expression.size() && identifierRest(static_cast<unsigned char>(expression[i]))) ++i;
                const std::string name(expression.substr(begin,i-begin));
                if (name=="true" || name=="false") continue;
                if (!isInt(name)) return false;
                hasInteger=true;
            } else if (std::isdigit(c)) {
                while(i<expression.size() && std::isdigit(static_cast<unsigned char>(expression[i]))) ++i;
                if(i<expression.size() && (identifierStart(static_cast<unsigned char>(expression[i])) || expression[i]=='.')) return false;
            } else if (std::string_view("()+-*/%<>=!&|?:").find(c)!=std::string_view::npos) ++i;
            else return false;
        }
        return hasInteger;
    };
    // Integer-vector destinations do not change the type of a floating RHS.
    // In particular, (texsize.xy*uv)%2 is a floating remainder followed by
    // truncation on assignment. Use native integer arithmetic only for a
    // syntactically integer-only expression; leave mixed expressions on the
    // floating path. This is not a general expression type checker.
    const auto vectorIntegerExpression = [&](const std::string& expression) {
        static const std::regex token(R"([A-Za-z_][A-Za-z_0-9]*|[0-9]+|[^\s])");
        bool member=false;
        for(auto it=std::sregex_iterator(expression.begin(),expression.end(),token); it!=std::sregex_iterator{}; ++it) {
            const auto v=it->str();
            if(member) {
                if(v.size()>4 || v.find_first_not_of("xyzwrgba")!=std::string::npos) return false;
                member=false; continue;
            }
            if(identifierStart(v[0])) {
                const auto local=localTypes.find(v);
                const auto ctor=scalarType(v);
                if(ctor=="int" || ctor.starts_with("ivec") || v=="true" || v=="false") continue;
                if(local==localTypes.end() || (local->second!="int" && !local->second.starts_with("ivec"))) return false;
            } else if(v==".") {
                // Distinguish swizzles from decimal points, including .5.
                member=true;
            } else if(!std::isdigit(static_cast<unsigned char>(v[0])) &&
                     std::string_view("()+-*/%<>=!&|?:,[]").find(v)==std::string_view::npos) return false;
        }
        return !member;
    };
    const auto integerMode = [&](const std::string& type,const std::string& expression) {
        return type=="int" || (type.starts_with("ivec") && vectorIntegerExpression(expression));
    };
    static const std::set<std::string> controlKeywords{"if","else","for","while","do","break","continue","return","switch","case","default","discard","const","int","bool","void"};
    static const std::regex increment(R"(^(?:([A-Za-z_][A-Za-z0-9_]*)\s*(\+\+|--)|(\+\+|--)\s*([A-Za-z_][A-Za-z0-9_]*))$)");
    std::function<bool(const std::string&,std::string&,unsigned)> emitStatement;
    emitStatement = [&](const std::string& statement, std::string& result,
                                   unsigned level) -> bool {
        std::smatch match;
        std::string converted;
        const std::string indent(level * 4, ' ');
        const auto items=numericDeclarators(statement);
        if (items.size()>1) {
            for (const auto& item : items) if (!emitStatement(item,result,level)) return false;
            return true;
        }
        if (statement == "break" || statement == "continue") {
            if (!loopDepth) { t.error=statement+" outside shader loop"; return false; }
            result += indent + statement + ";\n";
        } else if (std::regex_match(statement,match,increment)) {
            const std::string name=match[1].matched ? match[1].str() : match[4].str();
            const std::string op=match[1].matched ? match[2].str() : match[3].str();
            if (constants.contains(name)) { t.error="cannot modify const local: "+name; return false; }
            if (!validShaderQ(name) && (!locals.contains(name) || (localTypes.at(name)!="int" && localTypes.at(name)!="float"))) {
                t.error="increment requires numeric scalar local: "+name; return false;
            }
            result += indent + emittedName(name) + op + ";\n";
        } else if (!returnType.empty() && statement.starts_with("return") &&
            statement.size()>6 && !identifierRest(static_cast<unsigned char>(statement[6]))) {
            if (!translateTyped(trim(statement.substr(6)),locals,converted,t.error,external,true,integerMode(returnType,trim(statement.substr(6))),aliases)) return false;
            if (converted.empty()) { t.error="helper return requires a value"; return false; }
            result += indent + "return " + returnType + "(" + converted + ");\n";
            hasReturn=true;
        } else if (std::regex_match(statement, match, declaration)) {
            const std::string name = match[3];
            if (!validName(name) || name == "ret" || name.starts_with("md_") || name.starts_with("gl_") ||
                scopeNames.contains(name) || controlKeywords.contains(name) || !scalarType(name).empty()) {
                t.error = "reserved or duplicate local name: " + name; return false;
            }
            // HLSL permits ordinary variables named after math intrinsics.
            // Rename them to avoid GLSL function/reserved-name collisions.
            static const std::set<std::string> intrinsicNames{
                "sin","cos","tan","asin","acos","atan","atan2","abs","sqrt","pow","exp","exp2","log","log2",
                "floor","ceil","round","min","max","clamp","saturate","frac","fract","lerp","mix","step",
                "smoothstep","dot","length","normalize","distance","reflect","sign","fmod","mod","mul","transpose","cross","lum","rsqrt"};
            std::string probe, probeError;
            const bool builtin=translateExpression(name, {}, probe, probeError, external);
            if (builtin && !intrinsicNames.contains(name)) {
                t.error = "local shadows a shader builtin: " + name; return false;
            }
            const bool isConst = match[1].matched;
            if (isConst && !match[4].matched) { t.error="const local requires an initializer: "+name; return false; }
            const auto type=scalarType(match[2]);
            const auto width=shaderVectorWidth(match[2].str());
            // Translate before installing the new binding: an inner initializer
            // can refer to the outer variable of the same name.
            if (match[4].matched && !translateTyped(match[4].str(), locals, converted, t.error, external,
                                                         !returnType.empty(), integerMode(type,match[4].str()), aliases)) return false;
            if (builtin || locals.contains(name) || name=="output" || name=="input" || name=="sample") aliases[name]="md_local_"+std::to_string(++aliasSerial);
            else aliases.erase(name);
            if (isConst) constants.insert(name); else constants.erase(name);
            scopeNames.insert(name);
            locals.insert(name);
            localWidths[name] = width;
            localTypes[name] = type;
            result += indent + type + " " + emittedName(name);
            if (match[4].matched) result += " = " + coerceLocal(name,width,converted);
            result += ";\n";
        } else if (std::regex_match(statement, match, assignment)) {
            std::string target;
            if (constants.contains(match[1].str())) { t.error="cannot modify const local: "+match[1].str(); return false; }
            if (!returnType.empty() && !locals.contains(match[1].str()) &&
                !validShaderQ(match[1].str()) && mutableInputWidth(match[1].str())!=4 && match[1].str()!="hue_shader") {
                t.error="helper assignment requires a local or parameter"; return false;
            }
            if (!writableShaderTarget(match[1].str(), match[2].str(), localWidths,
                                      target, t.error)) return false;
            if (!translateTyped(match[4].str(), locals, converted, t.error, external, !returnType.empty(), locals.contains(match[1].str()) && integerMode(localTypes.at(match[1].str()),match[4].str()),aliases)) return false;
            const auto name = match[1].str();
            const unsigned width = match[2].matched ? unsigned(match[2].length()) :
                (locals.contains(name) ? localWidths.at(name) : mutableInputWidth(name));
            result += indent + emittedName(name) + (match[2].matched ? "."+match[2].str() : "") + " " + match[3].str() + " " +
                coerceLocal(name,width,converted) + ";\n";
        } else {
            // HLSL permits expression statements; the value is discarded,
            // not implicitly assigned to ret. Preserve helper-call effects.
            // Validate syntax with the bounded expression parser as well as
            // identifier checks, rather than accepting arbitrary token lists.
            if (!scalarType(trim(statement)).empty() || controlKeywords.contains(trim(statement))) {
                t.error="incomplete shader statement: "+statement; return false;
            }
            std::string syntax;
            if (!translateTyped(statement,locals,converted,t.error,external,!returnType.empty(),false,aliases)) return false;
            syntax=converted;
            if (!lowerFloatRemainder(syntax,t.error)) {
                t.error = "unsupported shader statement: " + statement.substr(0, 80); return false;
            }
            result += indent + converted + ";\n";
        }
        return true;
    };
    // A bounded recursive parser admits braced and single-statement control flow. A shared
    // per-fragment iteration budget limits total loop-body entries across
    // nested loops and helper calls. For-loop steps retain native GLSL
    // continue semantics; they are not moved into the loop body.
    std::function<bool(std::string&, unsigned, bool)> parseBlock;
    parseBlock = [&](std::string& output, unsigned depth, bool single) -> bool {
        if (depth > 16) { t.error = "shader branch nesting exceeds sixteen levels"; return false; }
        while (true) {
            skipWhitespace();
            if (cursor >= source.size()) {
                t.error = "unterminated shader_body block"; return false;
            }
            if (source[cursor] == '}') {
                if (single) { t.error="missing shader control-flow body"; return false; }
                ++cursor; return true;
            }
            if (++statementCount > 128) {
                t.error = "more than 128 shader statements"; return false;
            }
            const auto parseBody=[&](std::string& code) {
                skipWhitespace();
                const bool braced=cursor<source.size() && source[cursor]=='{';
                if (braced) ++cursor;
                scopeNames.clear();
                return parseBlock(code,depth+1,!braced);
            };
            if (source[cursor]=='{') {
                const auto saved=locals, savedConstants=constants, savedScope=scopeNames;
                const auto savedWidths=localWidths;
                const auto savedTypes=localTypes, savedAliases=aliases;
                std::string block;
                if (!parseBody(block)) return false;
                locals=saved; constants=savedConstants; scopeNames=savedScope;
                localWidths=savedWidths; localTypes=savedTypes; aliases=savedAliases;
                const std::string indent(depth*4,' ');
                output+=indent+"{\n"+block+indent+"}\n";
            } else if (hasKeyword("if")) {
                cursor += 2;
                skipWhitespace();
                if (cursor >= source.size() || source[cursor] != '(') {
                    t.error = "expected if (condition)"; return false;
                }
                const auto start = ++cursor;
                int parentheses = 1;
                for (; cursor < source.size() && parentheses > 0; ++cursor) {
                    if (source[cursor] == '(') ++parentheses;
                    else if (source[cursor] == ')') --parentheses;
                }
                if (parentheses != 0) { t.error = "unterminated if condition"; return false; }
                std::string condition;
                const auto rawCondition=source.substr(start,cursor-start-1);
                if (trim(rawCondition).empty()) { t.error="empty if condition"; return false; }
                if (!translateTyped(rawCondition, locals, condition, t.error, external,
                                         !returnType.empty(),integerCondition(rawCondition),aliases,true)) return false;
                const auto saved = locals;
                const auto savedWidths = localWidths;
                const auto savedTypes = localTypes;
                const auto savedConstants = constants;
                const auto savedAliases=aliases;
                const auto savedScope=scopeNames;
                std::string thenBlock;
                if (!parseBody(thenBlock)) return false;
                locals = saved;
                localWidths = savedWidths;
                localTypes = savedTypes;
                constants = savedConstants; aliases=savedAliases; scopeNames=savedScope;
                const std::string indent(depth * 4, ' ');
                output += indent + "if (" + condition + ") {\n" + thenBlock + indent + "}\n";
                skipWhitespace();
                if (hasKeyword("else")) {
                    cursor += 4;
                    std::string elseBlock;
                    if (!parseBody(elseBlock)) return false;
                    locals = saved;
                    localWidths = savedWidths;
                    localTypes = savedTypes;
                    constants = savedConstants; aliases=savedAliases; scopeNames=savedScope;
                    output += indent + "else {\n" + elseBlock + indent + "}\n";
                }
            } else if (hasKeyword("for") || hasKeyword("while")) {
                const bool isFor=hasKeyword("for");
                cursor += isFor ? 3 : 5;
                skipWhitespace();
                if (cursor>=source.size() || source[cursor]!='(') {
                    t.error="expected loop header"; return false;
                }
                const auto start=++cursor;
                int parens=1;
                std::vector<std::string> clauses;
                auto clauseStart=start;
                for (;cursor<source.size() && parens>0;++cursor) {
                    const char c=source[cursor];
                    if (c=='(') ++parens;
                    else if (c==')') --parens;
                    if ((c==';' && parens==1) || (c==')' && parens==0)) {
                        clauses.push_back(trim(source.substr(clauseStart,cursor-clauseStart)));
                        clauseStart=cursor+1;
                    }
                }
                if (parens || clauses.size()!=(isFor?3u:1u)) {
                    t.error="malformed shader loop header"; return false;
                }
                const auto saved=locals;
                const auto savedWidths=localWidths;
                const auto savedTypes=localTypes;
                const auto savedConstants=constants;
                const auto savedAliases=aliases;
                const auto savedScope=scopeNames;
                scopeNames.clear();
                const auto translateClause=[&](const std::string& rawClause, bool allowDeclaration, std::string& out) {
                    if (rawClause.empty()) return true;
                    if (numericDeclarators(rawClause).size()>1) { t.error="multiple loop initializer declarations unsupported"; return false; }
                    std::smatch m;
                    if (!std::regex_match(rawClause,m,assignment) && !std::regex_match(rawClause,m,increment) &&
                        !(allowDeclaration && std::regex_match(rawClause,m,declaration))) {
                        t.error="unsupported shader loop initializer or step"; return false;
                    }
                    if (!emitStatement(rawClause,out,0)) return false;
                    out=trim(out);
                    out.pop_back(); // remove the statement's terminating semicolon
                    return true;
                };
                std::string init,condition,step;
                if (isFor && !translateClause(clauses[0],true,init)) return false;
                const auto& rawCondition=clauses[isFor?1:0];
                if (rawCondition.empty()) {
                    if (!isFor) { t.error="empty while condition"; return false; }
                    condition="true";
                } else if (!translateTyped(rawCondition,locals,condition,t.error,external,!returnType.empty(),integerCondition(rawCondition),aliases,true)) return false;
                if (isFor && !translateClause(clauses[2],false,step)) return false;
                usesLoops=true;
                ++loopDepth;
                std::string loopBody;
                if (!parseBody(loopBody)) return false;
                --loopDepth;
                locals=saved; localWidths=savedWidths; localTypes=savedTypes; constants=savedConstants; aliases=savedAliases; scopeNames=savedScope;
                const std::string indent(depth*4,' ');
                const std::string guard="md_loop_budget > 0 && bool("+condition+") && md_loop_budget > 0";
                output+=indent+(isFor ? "for ("+init+"; "+guard+"; "+step+")" : "while ("+guard+")")+" {\n";
                output+=indent+"    --md_loop_budget;\n"+loopBody+indent+"}\n";
            } else {
                // Split on a top-level semicolon, respecting constructor and
                // function argument parentheses, but never accepting braces.
                const auto start = cursor;
                int parentheses = 0;
                while (cursor < source.size()) {
                    const char c = source[cursor];
                    if (c == '(') ++parentheses;
                    else if (c == ')') --parentheses;
                    if (parentheses < 0 || c == '{' || (c == '}' && parentheses != 0)) break;
                    if (c == ';' && parentheses == 0) break;
                    if (c == '}' && parentheses == 0) break;
                    ++cursor;
                }
                if (cursor >= source.size() || source[cursor] != ';' || parentheses != 0) {
                    t.error = "unsupported statement or missing semicolon"; return false;
                }
                const std::string statement = trim(source.substr(start, cursor - start));
                ++cursor;
                if (!statement.empty() && !emitStatement(statement, output, depth)) return false;
            }
            if (single) return true;
        }
    };
    // Stage inputs are normally locals in main. For shaders with helpers,
    // promote them to per-invocation globals and initialize them in main
    // before any preset statement executes (see the emission step below).
    std::string presetGlobalDecls, presetGlobalInit;
    for (const auto& decl : presetGlobals) {
        std::smatch match;
        if (!std::regex_match(decl,match,declaration)) {
            t.error="unsupported global declaration: "+decl.substr(0,80); return t;
        }
        const auto name=match[3].str(), type=scalarType(match[2].str());
        if (name=="main" || name=="ubo" || name=="outColor" || name=="vUV" || name=="vUVOffset" || name=="vGlobalUV" || name=="vPolar" ||
            name=="aspectRatio" || name=="previousFrame" || name.starts_with("gl_")) {
            t.error="reserved global name: "+name; return t;
        }
        if (match[4].matched && std::regex_search(match[4].str(),std::regex("\\b"+name+"\\b"))) {
            t.error="global initializer refers to itself: "+name; return t;
        }
        if (match[4].matched && std::regex_search(match[4].str(),std::regex(R"(\bret\b)"))) {
            t.error="ret is only available in shader_body"; return t;
        }
        std::string code;
        if (!emitStatement(decl,code,0)) return t;
        presetGlobalDecls+=type+" "+emittedName(name)+";\n";
        // An initializer may read earlier globals and per-frame inputs.
        // Initialize after the generated MilkDrop inputs, before shader_body.
        const auto eq=code.find('=');
        presetGlobalInit+="    "+emittedName(name)+(eq==std::string::npos ? " = "+type+"(0);\n" : " "+code.substr(eq));
    }
    const auto globalNames=locals, globalConstants=constants;
    const auto globalAliases=aliases;
    const auto globalWidths=localWidths;
    const auto globalTypes=localTypes;
    for (const auto& h : helpers) {
        std::string probe, ignored;
        if (h.name.starts_with("md_") || controlKeywords.contains(h.name) || h.name=="main" || h.name=="aspectRatio" ||
            translateExpression(h.name,{},probe,ignored,external) || globalNames.contains(h.name) || !helperNames.insert(h.name).second) {
            t.error="reserved or duplicate helper name: "+h.name; return t;
        }
        locals=globalNames; localWidths=globalWidths; localTypes=globalTypes; constants=globalConstants; aliases=globalAliases; scopeNames.clear();
        std::string args, params=trim(h.params);
        static const std::regex parameter(R"(^((?:(?:float|half)(?:1|[234](?:x[234])?)?|double[1-4]?)|bool|int[1-4]?)\s+([A-Za-z_][A-Za-z0-9_]*)$)");
        while (!params.empty()) {
            const auto comma=params.find(',');
            const auto p=trim(params.substr(0,comma)); std::smatch match;
            if (!std::regex_match(p,match,parameter) || std::string(match[2]).starts_with("md_") ||
                match[2].str()==h.name || controlKeywords.contains(match[2].str()) || !locals.insert(match[2]).second || locals.size()>globalNames.size()+16) {
                t.error="unsupported helper parameter: "+p; return t;
            }
            // Permit normal HLSL parameters such as uv, but don't permit
            // shadowing functions or constructors (which are token-mapped).
            const auto paramName=match[2].str();
            if (translateExpression(paramName,{},probe,ignored,external) &&
                paramName!="uv" && paramName!="uv_orig" && paramName!="rad" && paramName!="ang" && paramName!="time") {
                t.error="helper parameter shadows a function: "+paramName; return t;
            }
            scopeNames.insert(paramName);
            localWidths[paramName]=shaderVectorWidth(match[1].str());
            localTypes[paramName]=scalarType(match[1].str());
            if (!args.empty()) args+=", ";
            args+=scalarType(match[1].str())+" "+paramName;
            if(comma==std::string::npos) break;
            params=trim(params.substr(comma+1));
            if(params.empty()) { t.error="empty helper parameter"; return t; }
        }
        cursor=h.start; returnType=scalarType(h.type); hasReturn=false;
        std::string code;
        if (!parseBlock(code,1,false) || cursor!=h.end || !hasReturn) {
            if(t.error.empty()) t.error="helper missing return: "+h.name;
            return t;
        }
        glslHelpers+=returnType+" "+h.name+"("+args+") {\n"+code+"}\n";
        external.insert(h.name);
        helperResultTypes[h.name]=expressionType(returnType);
    }
    locals=globalNames; localWidths=globalWidths; localTypes=globalTypes; constants=globalConstants; aliases=globalAliases; scopeNames.clear(); returnType.clear(); cursor=open+1;
    if (!parseBlock(glslStatements, 1,false) || !trim(source.substr(cursor)).empty()) {
        if (t.error.empty()) t.error = "unexpected shader code after shader_body";
        return t;
    }
    // Blur is a three-level GPU downsample chain; only emit a request for
    // source code that actually calls a blur function (not the helper body).
    for (int level = 1; level <= 3; ++level) {
        const std::regex invocation("\\bGetBlur" + std::to_string(level) + "\\s*\\(");
        if (std::regex_search(body, invocation) || used("sampler_blur"+std::to_string(level))) t.maxBlurLevel = level;
    }
    // All output stages reuse the established GlobalUniforms layout/binding.
    // Main texture in warp samples last frame; main texture in composite
    // samples the *completed current feedback* and is presentation-only.
    const std::string header = R"GLSL(#version 450
#extension GL_GOOGLE_include_directive : require
#include "warp_uv_common.glsl"
layout(set=0, binding=1) uniform sampler2D previousFrame;
// Progressive downsampled feedback images (one pyramid per active stage).
layout(set=0, binding=3) uniform sampler2D md_blur1;
layout(set=0, binding=4) uniform sampler2D md_blur2;
layout(set=0, binding=5) uniform sampler2D md_blur3;
layout(location=0) in vec2 vUV;
)GLSL";
    t.glsl = header;
    if (stage == Stage::Warp && mesh) t.glsl += "layout(location=1) in vec2 vUVOffset;\nlayout(location=2) in vec2 vGlobalUV;\n";
    if (stage == Stage::Composite || mesh) t.glsl += "layout(location=3) in vec2 vPolar;\n";
    t.glsl += R"GLSL(layout(location=0) out vec4 outColor;
const int sampler_main=0;
const int sampler_fw_main=1;
const int sampler_fc_main=2;
const int sampler_pw_main=3;
const int sampler_pc_main=4;
const int sampler_blur1=5;
const int sampler_blur2=6;
const int sampler_blur3=7;
// Hash retained for frame random uniforms. Built-in noise uses image samplers.
uint md_noiseHash(uint x) {
    x ^= x >> 16u;
    x *= 0x7feb352du;
    x ^= x >> 15u;
    x *= 0x846ca68bu;
    x ^= x >> 16u;
    return x;
}
float md_noise01(uint value) {
    return float(value & 0x00ffffffu) / 16777215.0;
}
vec4 md_tex3D(int samplerId, vec3 coord) {
    return vec4(0.0); // unused or validated sampler dispatch inserted above
}
// Stage 9: blur images contain RGBA8 normalized range-encoded colors.
// Decode AFTER bilinear sampling (the range conversion is affine). Edge
// darkening already affected blur1 at generation, and thus blur2/blur3 too.
vec3 md_GetBlur1(vec2 coord) {
    vec2 halfTexel = 0.5 / vec2(textureSize(md_blur1,0));
    vec3 packed = texture(md_blur1,clamp(coord,halfTexel,vec2(1.0)-halfTexel)).rgb;
    return vec3(ubo.blurRanges12.x) + packed * (ubo.blurRanges12.y-ubo.blurRanges12.x);
}
vec3 md_GetBlur2(vec2 coord) {
    vec2 halfTexel = 0.5 / vec2(textureSize(md_blur2,0));
    vec3 packed = texture(md_blur2,clamp(coord,halfTexel,vec2(1.0)-halfTexel)).rgb;
    return vec3(ubo.blurRanges12.z) + packed * (ubo.blurRanges12.w-ubo.blurRanges12.z);
}
vec3 md_GetBlur3(vec2 coord) {
    vec2 halfTexel = 0.5 / vec2(textureSize(md_blur3,0));
    vec3 packed = texture(md_blur3,clamp(coord,halfTexel,vec2(1.0)-halfTexel)).rgb;
    return vec3(ubo.blurRanges3Edge.x) + packed * (ubo.blurRanges3Edge.y-ubo.blurRanges3Edge.x);
}
const float pi=3.14159265358979323846;
// HLSL fmod uses truncation, unlike GLSL mod (floor), for negative inputs.
float md_fmod(float x, float y) { return x - y * trunc(x / y); }
vec2 md_fmod(vec2 x, vec2 y) { return x - y * trunc(x / y); }
vec2 md_fmod(vec2 x, float y) { return md_fmod(x, vec2(y)); }
vec2 md_fmod(float x, vec2 y) { return md_fmod(vec2(x), y); }
vec3 md_fmod(vec3 x, vec3 y) { return x - y * trunc(x / y); }
vec3 md_fmod(vec3 x, float y) { return md_fmod(x, vec3(y)); }
vec3 md_fmod(float x, vec3 y) { return md_fmod(vec3(x), y); }
vec4 md_fmod(vec4 x, vec4 y) { return x - y * trunc(x / y); }
vec4 md_fmod(vec4 x, float y) { return md_fmod(x, vec4(y)); }
vec4 md_fmod(float x, vec4 y) { return md_fmod(vec4(x), y); }
float md_saturate(float x) { return clamp(x,0.0,1.0); }
vec2 md_saturate(vec2 x) { return clamp(x,0.0,1.0); }
vec3 md_saturate(vec3 x) { return clamp(x,0.0,1.0); }
vec4 md_saturate(vec4 x) { return clamp(x,0.0,1.0); }
vec4 md_tex2D(int samplerId, vec2 coord) {
    // Direct blur reads intentionally return packed texels, unlike GetBlurN.
    if (samplerId == sampler_blur1) return texture(md_blur1, coord);
    if (samplerId == sampler_blur2) return texture(md_blur2, coord);
    if (samplerId == sampler_blur3) return texture(md_blur3, coord);
    // Point samplers bypass the image's linear VkSampler. Each texel is
    // addressed explicitly so wrap and clamp coexist in one descriptor set.
    // Normalized coordinate u selects texel floor(u*N); exactly u=1 wraps
    // to texel 0, while clamp selects texel N-1.
    if (samplerId == sampler_pw_main || samplerId == sampler_pc_main) {
        ivec2 dimensions = textureSize(previousFrame, 0);
        vec2 uvPoint = samplerId == sampler_pw_main
            ? fract(coord) : clamp(coord, vec2(0.0), vec2(1.0));
        ivec2 texel = clamp(ivec2(floor(uvPoint * vec2(dimensions))),
                            ivec2(0), dimensions - ivec2(1));
        return texelFetch(previousFrame, texel, 0);
    }
    if (samplerId == sampler_fc_main) {
        vec2 halfTexel = vec2(0.5) / vec2(textureSize(previousFrame,0));
        return texture(previousFrame, clamp(coord,halfTexel,vec2(1.0)-halfTexel));
    }
    // The renderer binds a repeat/linear sampler for these programmable stages.
    return texture(previousFrame, coord);
}
vec3 md_GetPixel(vec2 coord) { return md_tex2D(sampler_main,coord).rgb; }
#include "hdr_present.glsl"
)GLSL";
    if (!t.textures.empty()) {
        std::string declarations, cases, volumeCases;
        for (unsigned i = 0; i < t.textures.size(); ++i) {
            const auto& texture = t.textures[i];
            const auto index = std::to_string(i);
            const auto image = "md_external_image_" + index;
            declarations += "layout(set=0,binding=" + std::to_string(6+i) + ") uniform " + (texture.volume ? "sampler3D " : "sampler2D ") + image + ";\n";
            declarations += "const int " + texture.sampler + "=" + std::to_string(11+i) + ";\n";
            (texture.volume ? volumeCases : cases) += "    if (samplerId == " + texture.sampler + ") return texture(" + image + ",coord);\n";
        }
        for (const auto& [name, slot] : sizeSlots) {
            const auto image = "md_external_image_" + std::to_string(slot);
            if (declaredSizes.contains(name)) {
                const auto dims = "vec2(textureSize(" + image + ",0)" + (t.textures[slot].volume ? ".xy" : "") + ")";
                declarations += "#define " + name + " vec4(" + dims + ",1.0/" + dims + ")\n";
            }
        }
        const std::string fn3 = "vec4 md_tex3D(int samplerId, vec3 coord) {\n";
        const std::string fn2 = "vec4 md_tex2D(int samplerId, vec2 coord) {\n";
        const auto at = t.glsl.find(fn3);
        t.glsl.insert(at + fn3.size(), volumeCases);
        t.glsl.insert(at, declarations);
        t.glsl.insert(t.glsl.find(fn2) + fn2.size(), cases);
    }
    // Preserve sampler dispatch and blur decoding while converting coordinates.
    for (const auto* name : {"md_GetPixel","md_GetBlur1","md_GetBlur2","md_GetBlur3"}) {
        for (const auto* type : {"float","vec3","vec4"})
            t.glsl += std::string("vec3 ")+name+"("+type+" coord) { return "+name+"(vec2(coord)); }\n";
    }
    for (const auto* type : {"float","vec3","vec4"})
        t.glsl += std::string("vec4 md_tex2D(int samplerId, ")+type+" coord) { return md_tex2D(samplerId, vec2(coord)); }\n";
    for (const auto* type : {"float","vec4"})
        t.glsl += std::string("vec4 md_tex3D(int samplerId, ")+type+" coord) { return md_tex3D(samplerId, vec3(coord)); }\n";
    t.glsl += matrixAndIntrinsicHelpers();
    t.glsl += presetArrayDecls;
    if (usesLoops) t.glsl += "int md_loop_budget;\n";
    // Original include.fx aliases q1..q32 to the packed registers. The
    // backing vectors are invocation-local, so both spellings stay in sync.
    for (unsigned i=0;i<32;++i) {
        t.glsl+="#define q"+std::to_string(i+1)+" _q"+char('a'+i/4)+"."+"xyzw"[i%4]+"\n";
    }
    const auto mainOffset=t.glsl.size();
    t.glsl += R"GLSL(void main() {
    vec2 uv_orig = vUV;
)GLSL";
    if (stage == Stage::Warp) {
        t.glsl += mesh ? "    vec2 uv = vGlobalUV + vUVOffset;\n" :
                         "    vec2 uv = globalWarpUV(vUV);\n";
    } else {
        t.glsl += "    vec2 uv = vUV;\n";
    }
    t.glsl += R"GLSL(    float time = ubo.shaderPreset.x;
    float progress = ubo.shaderPreset.y;
    vec4 rand_preset = ubo.shaderRandPreset;
    vec4 slow_roam_cos = 0.5 + 0.5*cos(time*vec4(0.005,0.008,0.013,0.022));
    vec4 slow_roam_sin = 0.5 + 0.5*sin(time*vec4(0.005,0.008,0.013,0.022));
    vec4 roam_cos = 0.5 + 0.5*cos(time*vec4(0.3,1.3,5.0,20.0));
    vec4 roam_sin = 0.5 + 0.5*sin(time*vec4(0.3,1.3,5.0,20.0));
    float fps = ubo.shaderTiming.x;
    float frame = ubo.shaderTiming.y;
    vec4 aspect = vec4(1.0, 1.0, 1.0, 1.0);
    float aspectRatio = ubo.resolution.x / max(ubo.resolution.y, 1.0);
    aspect.xy = aspectRatio > 1.0 ? vec2(1.0, 1.0 / aspectRatio)
                                  : vec2(aspectRatio, 1.0);
    aspect.zw = 1.0 / aspect.xy;
)GLSL";
    t.glsl += (stage == Stage::Composite || mesh)
        ? "    float rad = vPolar.x;\n    float ang = vPolar.y;\n"
        : "    vec2 md_polar = mdShaderWarpPolar(uv_orig);\n    float rad = md_polar.x;\n    float ang = md_polar.y;\n";
    if (stage == Stage::Composite) t.glsl += R"GLSL(    vec3 hue_shader = mix(mix(ubo.shaderHueCorners[1].rgb,ubo.shaderHueCorners[0].rgb,uv_orig.x),
                          mix(ubo.shaderHueCorners[3].rgb,ubo.shaderHueCorners[2].rgb,uv_orig.x),uv_orig.y);
)GLSL";
    t.glsl += R"GLSL(    float pixelsx = ubo.resolution.x;
    float pixelsy = ubo.resolution.y;
    float bass = ubo.shaderAudio.x, mid = ubo.shaderAudio.y;
    float treb = ubo.shaderAudio.z, vol = ubo.shaderAudio.w;
    float bass_att = ubo.shaderAudioAtt.x, mid_att = ubo.shaderAudioAtt.y;
    float treb_att = ubo.shaderAudioAtt.z, vol_att = ubo.shaderAudioAtt.w;
    float blur1_min = ubo.blurRanges12.x, blur1_max = ubo.blurRanges12.y;
    float blur2_min = ubo.blurRanges12.z, blur2_max = ubo.blurRanges12.w;
    float blur3_min = ubo.blurRanges3Edge.x, blur3_max = ubo.blurRanges3Edge.y;
    float blur1_edge_darken = ubo.blurRanges3Edge.z;
    vec4 _qa = ubo.shaderQ[0], _qb = ubo.shaderQ[1];
    vec4 _qc = ubo.shaderQ[2], _qd = ubo.shaderQ[3];
    vec4 _qe = ubo.shaderQ[4], _qf = ubo.shaderQ[5];
    vec4 _qg = ubo.shaderQ[6], _qh = ubo.shaderQ[7];
    vec2 md_main_dimensions = vec2(textureSize(previousFrame, 0));
    vec4 texsize = vec4(md_main_dimensions, 1.0 / md_main_dimensions);
    // Per-frame pseudo-random offsets, shared by all pixels in the frame.
    uint md_frameSeed = uint(max(frame, 0.0));
    vec4 rand_frame = vec4(md_noise01(md_noiseHash(md_frameSeed + 11u)),
                           md_noise01(md_noiseHash(md_frameSeed + 23u)),
                           md_noise01(md_noiseHash(md_frameSeed + 37u)),
                           md_noise01(md_noiseHash(md_frameSeed + 53u)));
    mat4x3 rot_s1 = ubo.shaderRotations[0];
    mat4x3 rot_s2 = ubo.shaderRotations[1];
    mat4x3 rot_s3 = ubo.shaderRotations[2];
    mat4x3 rot_s4 = ubo.shaderRotations[3];
    mat4x3 rot_d1 = ubo.shaderRotations[4];
    mat4x3 rot_d2 = ubo.shaderRotations[5];
    mat4x3 rot_d3 = ubo.shaderRotations[6];
    mat4x3 rot_d4 = ubo.shaderRotations[7];
    mat4x3 rot_f1 = ubo.shaderRotations[8];
    mat4x3 rot_f2 = ubo.shaderRotations[9];
    mat4x3 rot_f3 = ubo.shaderRotations[10];
    mat4x3 rot_f4 = ubo.shaderRotations[11];
    mat4x3 rot_vf1 = ubo.shaderRotations[12];
    mat4x3 rot_vf2 = ubo.shaderRotations[13];
    mat4x3 rot_vf3 = ubo.shaderRotations[14];
    mat4x3 rot_vf4 = ubo.shaderRotations[15];
    mat4x3 rot_uf1 = ubo.shaderRotations[16];
    mat4x3 rot_uf2 = ubo.shaderRotations[17];
    mat4x3 rot_uf3 = ubo.shaderRotations[18];
    mat4x3 rot_uf4 = ubo.shaderRotations[19];
    mat4x3 rot_rand1 = ubo.shaderRotations[20];
    mat4x3 rot_rand2 = ubo.shaderRotations[21];
    mat4x3 rot_rand3 = ubo.shaderRotations[22];
    mat4x3 rot_rand4 = ubo.shaderRotations[23];
    vec3 ret = vec3(0.0);
)GLSL";
    // No new .milk syntax: only the final composite may use the optional HDR
    // swapchain. Warp must still clamp to the Geiss 8-bit feedback canvas.
    if (!helpers.empty() || !presetGlobals.empty()) {
        const auto mainPrefix=t.glsl.substr(mainOffset);
        std::string globals, initialization;
        std::size_t lineStart=mainPrefix.find('\n')+1;
        static const std::regex globalDecl(R"(^\s*(float|uint|vec[234]|mat[234]x[234])\s+([\s\S]+)$)");
        // Only split the fixed, generated initialization statements, never
        // arbitrary preset source. Some initializers span multiple lines.
        for (std::size_t start=lineStart;start<mainPrefix.size();) {
            const auto semi=mainPrefix.find(';',start);
            if(semi==std::string::npos) break;
            auto line=trim(stripComments(mainPrefix.substr(start,semi-start)));
            start=semi+1;
            std::smatch match;
            if (std::regex_match(line,match,globalDecl)) {
                const auto type=match[1].str(), items=match[2].str();
                unsigned depth=0; std::size_t begin=0;
                for (std::size_t k=0;k<=items.size();++k) {
                    if(k<items.size() && items[k]=='(') ++depth;
                    if(k<items.size() && items[k]==')') --depth;
                    if(k!=items.size() && (depth || items[k]!=',')) continue;
                    const auto item=trim(items.substr(begin,k-begin)); begin=k+1;
                    const auto eq=item.find('=');
                    const auto name=trim(item.substr(0,eq));
                    if(eq==std::string::npos || !validName(name)) { t.error="internal shader input declaration"; return t; }
                    if (name=="ret") initialization+="    "+type+" "+item+";\n";
                    else {
                        globals+=type+" "+name+";\n";
                        initialization+="    "+item+";\n";
                    }
                }
            } else initialization+="    "+line+";\n";
        }
        t.glsl.resize(mainOffset);
        t.glsl+=globals+presetGlobalDecls+glslHelpers+"void main() {\n"+initialization;
    }
    if (usesLoops) t.glsl += "    md_loop_budget = 1024;\n";
    t.glsl += presetGlobalInit + glslStatements;
    if (stage == Stage::Composite)
        t.glsl += "    outColor=vec4(mdPresentColor(ret),1.0);\n}\n";
    else
        t.glsl += "    outColor=vec4(clamp(ret,vec3(0.0),vec3(1.0)),1.0);\n}\n";
    t.supported = true;
    return t;
}

// Numbered INI values are slices of *one* shader, not distinct statements.
inline std::string assemble(const std::map<int, std::string>& lines) {
    std::string source;
    for (const auto& [index, part] : lines) {
        (void)index;
        source += part;
        source += '\n';
    }
    return source;
}

} // namespace milkdrop_shader
