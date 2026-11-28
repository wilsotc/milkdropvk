#include "milkdrop/preset_expression.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {
struct Token {
    enum class Kind { Name, Number, Symbol, End } kind = Kind::End;
    std::string text;
    double value = 0.0;
};

std::string lowercase(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<Token> tokenize(std::string_view source) {
    std::vector<Token> result;
    std::string text(source);
    for (std::size_t i = 0; i < text.size();) {
        if (result.size() > 8192) throw std::runtime_error("expression token limit exceeded");
        const auto ch = static_cast<unsigned char>(text[i]);
        if (std::isspace(ch)) { ++i; continue; }
        if (i + 1 < text.size() && text.substr(i, 2) == "//") {
            i = text.find('\n', i);
            if (i == std::string::npos) break;
            continue;
        }
        if (std::isalpha(ch) || ch == '_') {
            const auto start = i++;
            while (i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) || text[i] == '_')) ++i;
            result.push_back({Token::Kind::Name, lowercase(text.substr(start, i - start)), 0.0});
            continue;
        }
        if (std::isdigit(ch) || (ch == '.' && i + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[i+1])))) {
            char* end = nullptr;
            const double value = std::strtod(text.c_str() + i, &end);
            const auto consumed = static_cast<std::size_t>(end - (text.c_str() + i));
            if (!consumed || !std::isfinite(value)) throw std::runtime_error("invalid numeric literal");
            result.push_back({Token::Kind::Number, text.substr(i, consumed), value});
            i += consumed;
            continue;
        }
        const std::string pair = text.substr(i, 2);
        if (pair == "==" || pair == "!=" || pair == "<=" || pair == ">=" ||
            pair == "&&" || pair == "||" || pair == "+=" || pair == "-=" ||
            pair == "*=" || pair == "/=" || pair == "%=" ||
            pair == "&=" || pair == "|=" || pair == "~=") {
            result.push_back({Token::Kind::Symbol, pair, 0.0});
            i += 2;
            continue;
        }
        if (std::string("+-*/%^<>()=!,;?:&|~").find(text[i]) != std::string::npos) {
            result.push_back({Token::Kind::Symbol, text.substr(i++, 1), 0.0});
            continue;
        }
        throw std::runtime_error("unsupported character at position " + std::to_string(i) + ": " + text.substr(i, 1));
    }
    result.push_back({Token::Kind::End, "", 0});
    return result;
}

int precedence(const std::string& op) {
    // EEL gives && and || equal precedence and its three bitwise operations
    // share precedence, unlike the usual C/C++ operator table.
    if (op == "||" || op == "&&") return 1;
    if (op == "==" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=") return 2;
    if (op == "&" || op == "|" || op == "~") return 3;
    if (op == "+" || op == "-") return 4;
    if (op == "*" || op == "/" || op == "%") return 5;
    if (op == "^") return 6; // EEL exponentiation, right-associative.
    return -1;
}

bool supportedFunction(const std::string& name, std::size_t n) {
    const auto listed = [&](std::initializer_list<const char*> names) {
        for (const char* candidate : names) if (name == candidate) return true;
        return false;
    };
    if (n == 1) return listed({"sin", "cos", "tan", "asin", "acos", "atan", "abs", "sqrt", "sqr", "exp", "log", "log10", "floor", "ceil", "int", "sign", "bnot", "frac", "invsqrt", "rand", "randint"});
    if (n == 2) return listed({"pow", "mod", "fmod", "min", "max", "atan2", "above", "below", "equal", "band", "bor", "sigmoid", "step", "assign", "exec2"});
    if (n == 3) return listed({"if", "clamp", "mix", "lerp", "smoothstep", "exec3"});
    return false;
}
} // namespace

bool PresetProgram::compile(std::string_view source, std::string& error) {
    statements_.clear();
    try {
        const auto tokens = tokenize(source);
        std::size_t pos = 0;
        auto accept = [&](const char* name) -> bool {
            if (tokens[pos].text == name) { ++pos; return true; }
            return false;
        };
        auto expect = [&](const char* name) {
            if (!accept(name)) throw std::runtime_error(std::string("expected '") + name + "' near '" + tokens[pos].text + "'");
        };
        using Node = PresetProgram::Node;
        // Function-local recursive descent allows all expression trees to be
        // constructed only once, at preset load, not per video frame.
        std::function<std::unique_ptr<Node>(int, int)> expression;
        expression = [&](int minPrec, int depth) -> std::unique_ptr<Node> {
            if (depth > 64) throw std::runtime_error("expression nesting exceeds 64");
            std::unique_ptr<Node> left;
            if (accept("-") || accept("+") || accept("!")) {
                const std::string op = tokens[pos - 1].text;
                left = std::make_unique<Node>();
                left->kind = Node::Kind::Unary;
                left->name = op;
                left->args.push_back(expression(6, depth + 1));
            } else if (accept("(")) {
                left = expression(0, depth + 1);
                expect(")");
            } else if (tokens[pos].kind == Token::Kind::Number) {
                left = std::make_unique<Node>();
                left->kind = Node::Kind::Number;
                left->number = tokens[pos++].value;
            } else if (tokens[pos].kind == Token::Kind::Name) {
                std::string name = tokens[pos++].text;
                left = std::make_unique<Node>();
                left->name = std::move(name);
                if (accept("(")) {
                    left->kind = Node::Kind::Function;
                    if (!accept(")")) {
                        do { left->args.push_back(expression(0, depth + 1)); } while (accept(","));
                        expect(")");
                    }
                    if (!supportedFunction(left->name, left->args.size()))
                        throw std::runtime_error("unsupported function or arity: " + left->name);
                    if (left->name == "assign" && left->args[0]->kind != Node::Kind::Variable)
                        throw std::runtime_error("assign() requires a variable as its first argument");
                } else {
                    left->kind = Node::Kind::Variable;
                }
            } else {
                throw std::runtime_error("expected number, variable, or '(' near '" + tokens[pos].text + "'");
            }
            while (true) {
                // This form is common in later .milk presets. Both branches
                // are parsed, but only the selected branch runs on the CPU.
                if (tokens[pos].text == "?" && minPrec == 0) {
                    ++pos;
                    auto whenTrue = expression(0, depth + 1);
                    expect(":");
                    auto whenFalse = expression(0, depth + 1);
                    auto conditional = std::make_unique<Node>();
                    conditional->kind = Node::Kind::Conditional;
                    conditional->args.push_back(std::move(left));
                    conditional->args.push_back(std::move(whenTrue));
                    conditional->args.push_back(std::move(whenFalse));
                    left = std::move(conditional);
                    continue;
                }
                const int prec = precedence(tokens[pos].text);
                if (prec < minPrec) break;
                const std::string op = tokens[pos++].text;
                auto binary = std::make_unique<Node>();
                binary->kind = Node::Kind::Binary;
                binary->name = op;
                binary->args.push_back(std::move(left));
                binary->args.push_back(expression(prec + (op == "^" ? 0 : 1), depth + 1));
                left = std::move(binary);
            }
            return left;
        };
        while (tokens[pos].kind != Token::Kind::End) {
            if (accept(";")) continue;
            Statement stmt;
            // EEL permits expression-only statements (the result is discarded).
            // A few original presets contain e.g. "ob_bob_b + ob_b*sin(q2)";
            // executing that expression must not be mistaken for an assignment.
            const auto isAssignment = [&](std::size_t at) {
                if (tokens[at].kind != Token::Kind::Name) return false;
                const auto& op = tokens[at + 1].text;
                return op == "=" || op == "+=" || op == "-=" || op == "*=" ||
                       op == "/=" || op == "%=" || op == "&=" || op == "|=" || op == "~=";
            };
            if (isAssignment(pos)) {
                stmt.target = tokens[pos++].text;
                stmt.operation = tokens[pos++].text;
            }
            stmt.expression = expression(0, 0);
            if (tokens[pos].kind != Token::Kind::End) expect(";");
            statements_.push_back(std::move(stmt));
            if (statements_.size() > 2048) throw std::runtime_error("statement limit exceeded");
        }
        error.clear();
        return true;
    } catch (const std::exception& e) {
        statements_.clear();
        error = e.what();
        return false;
    }
}

namespace {
// EEL bitwise operands are converted to integers, not logical truth values.
// A defined 32-bit range keeps CPU and GLSL behavior aligned; clamp before
// conversion so NaN, infinity and out-of-range values cannot cause UB.
std::int32_t eelBits(double v) {
    if (!std::isfinite(v)) return 0;
    return static_cast<std::int32_t>(std::trunc(std::clamp(v, -2147483000.0, 2147483000.0)));
}
// NS-EEL's % and %= convert both operands to integers before remainder.
// This is distinct from fmod(x, y), which deliberately retains fractional
// operands. Presets such as ORB - Fireworks Sparkle use time%2 as a second-
// parity switch; a floating-point remainder breaks their alternating buffers.
double eelIntegerRemainder(double a, double b) {
    const std::int32_t rhs = eelBits(b);
    if (rhs == 0) return 0.0;
    return static_cast<double>(eelBits(a) % rhs);
}
}

double PresetProgram::evaluate(const Node& node, Variables& variables) {
    auto read = [&](std::size_t i) { return evaluate(*node.args[i], variables); };
    switch (node.kind) {
        case Node::Kind::Number: return node.number;
        case Node::Kind::Variable: {
            const auto it = variables.find(node.name);
            if (it != variables.end()) return it->second;
            if (node.name == "pi") return 3.14159265358979323846;
            if (node.name == "e") return 2.71828182845904523536;
            return 0.0;
        }
        case Node::Kind::Unary: {
            const double a = read(0);
            if (node.name == "-") return -a;
            if (node.name == "!") return a == 0.0 ? 1.0 : 0.0;
            return a;
        }
        case Node::Kind::Binary: {
            const double a = read(0);
            if (node.name == "&&") return a != 0 && read(1) != 0 ? 1.0 : 0.0;
            if (node.name == "||") return a != 0 || read(1) != 0 ? 1.0 : 0.0;
            const double b = read(1);
            if (node.name == "+") return a + b;
            if (node.name == "-") return a - b;
            if (node.name == "*") return a * b;
            if (node.name == "/") return b == 0 ? 0 : a / b;
            if (node.name == "%") return eelIntegerRemainder(a, b);
            if (node.name == "^") return std::pow(a, b);
            if (node.name == "&") return static_cast<double>(eelBits(a) & eelBits(b));
            if (node.name == "|") return static_cast<double>(eelBits(a) | eelBits(b));
            if (node.name == "~") return static_cast<double>(eelBits(a) ^ eelBits(b));
            if (node.name == "==") return a == b ? 1 : 0;
            if (node.name == "!=") return a != b ? 1 : 0;
            if (node.name == "<") return a < b ? 1 : 0;
            if (node.name == ">") return a > b ? 1 : 0;
            if (node.name == "<=") return a <= b ? 1 : 0;
            if (node.name == ">=") return a >= b ? 1 : 0;
            return 0;
        }
        case Node::Kind::Conditional:
            return read(0) != 0 ? read(1) : read(2);
        case Node::Kind::Function: {
            const std::string& fn = node.name;
            if (fn == "if") return read(0) != 0 ? read(1) : read(2);
            if (fn == "assign") {
                // assign(name, expression) is an EEL idiom. The target must
                // be a named variable; never create arbitrary l-values.
                const double v = read(1);
                variables[node.args[0]->name] = std::isfinite(v) ? v : 0.0;
                return variables[node.args[0]->name];
            }
            if (fn == "exec2") { (void)read(0); return read(1); }
            if (fn == "exec3") { (void)read(0); (void)read(1); return read(2); }
            if (fn == "rand" || fn == "randint") {
                // Per-preset deterministic RNG state, persistent across frames.
                // Side effects in the GPU per-pixel path are deliberately
                // unsupported; those programs use the CPU fallback.
                const double scale = read(0);
                const auto found = variables.find("__md_rng_state");
                std::uint32_t state = found == variables.end() ? 0x9e3779b9u
                    : static_cast<std::uint32_t>(found->second);
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                variables["__md_rng_state"] = double(state);
                if (fn == "randint") {
                    const double count = std::floor(scale);
                    return count > 0 ? std::floor((double(state) / 4294967296.0) * count) : 0.0;
                }
                return scale * (double(state) / 4294967296.0);
            }
            const double a = read(0);
            if (fn == "sin") return std::sin(a);
            if (fn == "cos") return std::cos(a);
            if (fn == "tan") return std::tan(a);
            if (fn == "asin") return std::asin(a);
            if (fn == "acos") return std::acos(a);
            if (fn == "atan") return std::atan(a);
            if (fn == "abs") return std::fabs(a);
            if (fn == "sqrt") return a < 0 ? 0 : std::sqrt(a);
            if (fn == "sqr") return a * a;
            if (fn == "exp") return std::exp(a);
            if (fn == "log") return a > 0 ? std::log(a) : 0;
            if (fn == "log10") return a > 0 ? std::log10(a) : 0;
            if (fn == "floor") return std::floor(a);
            if (fn == "ceil") return std::ceil(a);
            if (fn == "int") return std::trunc(a);
            if (fn == "sign") return (a > 0) - (a < 0);
            if (fn == "bnot") return a == 0 ? 1 : 0;
            if (fn == "frac") return a - std::floor(a);
            if (fn == "invsqrt") return a > 0 ? 1.0 / std::sqrt(a) : 0.0;
            const double b = read(1);
            if (fn == "pow") return std::pow(a, b);
            if (fn == "mod" || fn == "fmod") return b == 0 ? 0 : std::fmod(a, b);
            if (fn == "sigmoid") return 1.0 / (1.0 + std::exp(std::clamp(-a * b, -80.0, 80.0)));
            if (fn == "step") return b < a ? 0.0 : 1.0;
            if (fn == "min") return std::min(a, b);
            if (fn == "max") return std::max(a, b);
            if (fn == "atan2") return std::atan2(a, b);
            if (fn == "above") return a > b ? 1 : 0;
            if (fn == "below") return a < b ? 1 : 0;
            if (fn == "equal") return std::fabs(a - b) < 1e-9 ? 1 : 0;
            if (fn == "band") return a != 0 && b != 0 ? 1 : 0;
            if (fn == "bor") return a != 0 || b != 0 ? 1 : 0;
            if (fn == "clamp") return std::clamp(a, std::min(b, read(2)), std::max(b, read(2)));
            if (fn == "mix" || fn == "lerp") return a + (b - a) * read(2);
            if (fn == "smoothstep") {
                const double x = read(2);
                const double span = b - a;
                if (span == 0.0) return x < a ? 0.0 : 1.0;
                const double t = std::clamp((x - a) / span, 0.0, 1.0);
                return t * t * (3.0 - 2.0 * t);
            }
            return 0.0;
        }
    }
    return 0.0;
}

void PresetProgram::execute(Variables& variables) const {
    for (const auto& stmt : statements_) {
        const double rhs = evaluate(*stmt.expression, variables);
        if (stmt.target.empty()) continue; // legal expression-only EEL statement
        const double current = variables.contains(stmt.target) ? variables.at(stmt.target) : 0.0;
        double value = rhs;
        if (stmt.operation == "+=") value = current + rhs;
        if (stmt.operation == "-=") value = current - rhs;
        if (stmt.operation == "*=") value = current * rhs;
        if (stmt.operation == "/=") value = rhs == 0 ? 0 : current / rhs;
        if (stmt.operation == "%=") value = eelIntegerRemainder(current, rhs);
        if (stmt.operation == "&=") value = static_cast<double>(eelBits(current) & eelBits(rhs));
        if (stmt.operation == "|=") value = static_cast<double>(eelBits(current) | eelBits(rhs));
        if (stmt.operation == "~=") value = static_cast<double>(eelBits(current) ^ eelBits(rhs));
        variables[stmt.target] = std::isfinite(value) ? std::clamp(value, -1e12, 1e12) : 0.0;
    }
}

// GPU source is generated from the validated AST. No preset-controlled text is
// inserted as GLSL identifiers or executable source, only normalized AST nodes.
bool PresetProgram::emitGpuGlsl(std::string& glsl,
                                std::vector<std::string>& names,
                                std::string& error) const {
    glsl.clear();
    names.clear();
    if (empty()) { error = "no per-pixel equations"; return false; }
    std::set<std::string> all;
    const char* params[] = {"zoom", "rot", "dx", "dy", "cx", "cy", "sx", "sy", "warp", "zoomexp", "time"};
    for (auto name : params) all.insert(name);
    std::function<void(const Node&)> collect = [&](const Node& node) {
        if (node.kind == Node::Kind::Variable) all.insert(node.name);
        for (const auto& arg : node.args) collect(*arg);
    };
    bool requiresCpu = false;
    std::function<void(const Node&)> checkCpuOnly = [&](const Node& node) {
        if (node.kind == Node::Kind::Function &&
            (node.name == "rand" || node.name == "randint" ||
             node.name == "assign" || node.name == "exec2" || node.name == "exec3"))
            requiresCpu = true;
        for (const auto& arg : node.args) checkCpuOnly(*arg);
    };
    for (const auto& statement : statements_) {
        if (!statement.target.empty()) all.insert(statement.target);
        collect(*statement.expression);
        checkCpuOnly(*statement.expression);
    }
    if (requiresCpu) {
        error = "per-pixel side-effect functions require CPU fallback";
        return false;
    }
    if (all.size() > 96) {
        error = "GPU mesh input limit (96 variables) exceeded";
        return false;
    }
    names.assign(all.begin(), all.end());
    std::map<std::string, std::size_t> indices;
    for (std::size_t i = 0; i < names.size(); ++i) indices[names[i]] = i;
    auto nameOf = [&](const std::string& name) {
        return std::string("v") + std::to_string(indices.at(name));
    };
    auto literal = [](double value) {
        std::ostringstream ss;
        ss << std::scientific << std::setprecision(9) << static_cast<float>(value);
        return ss.str();
    };
    std::function<std::string(const Node&)> emit = [&](const Node& n) -> std::string {
        if (n.kind == Node::Kind::Number) return literal(n.number);
        if (n.kind == Node::Kind::Variable) return nameOf(n.name);
        if (n.kind == Node::Kind::Conditional)
            return "((" + emit(*n.args[0]) + ") != 0.0 ? (" +
                   emit(*n.args[1]) + ") : (" + emit(*n.args[2]) + "))";
        if (n.kind == Node::Kind::Unary) {
            const auto v = emit(*n.args[0]);
            if (n.name == "!") return "mdBool((" + v + ") == 0.0)";
            return "(" + n.name + v + ")";
        }
        if (n.kind == Node::Kind::Binary) {
            const std::string a = emit(*n.args[0]), b = emit(*n.args[1]);
            if (n.name == "/") return "mdDiv(" + a + "," + b + ")";
            if (n.name == "%") return "mdIntMod(" + a + "," + b + ")";
            if (n.name == "^") return "mdPow(" + a + "," + b + ")";
            if (n.name == "&" || n.name == "|" || n.name == "~") {
                const auto asBits = [](const std::string& s) {
                    return "int(clamp(" + s + ",-2147483000.0,2147483000.0))";
                };
                const char* op = n.name == "~" ? "^" : n.name.c_str();
                return "float((" + asBits(a) + ") " + op + " (" + asBits(b) + "))";
            }
            if (n.name == "&&" || n.name == "||")
                return "mdBool((" + a + " != 0.0) " + n.name + " (" + b + " != 0.0))";
            if (n.name == "==" || n.name == "!=" || n.name == "<" || n.name == ">" ||
                n.name == "<=" || n.name == ">=")
                return "mdBool((" + a + ")" + n.name + "(" + b + "))";
            return "((" + a + ")" + n.name + "(" + b + "))";
        }
        const std::string& fn = n.name;
        std::vector<std::string> a;
        for (const auto& arg : n.args) a.push_back(emit(*arg));
        if (fn == "if") return "((" + a[0] + ") != 0.0 ? (" + a[1] + ") : (" + a[2] + "))";
        if (fn == "above") return "mdBool(" + a[0] + ">" + a[1] + ")";
        if (fn == "below") return "mdBool(" + a[0] + "<" + a[1] + ")";
        if (fn == "equal") return "mdBool(abs(" + a[0] + "-" + a[1] + ")<1e-9)";
        if (fn == "band") return "mdBool(("+a[0]+" != 0.0) && ("+a[1]+" != 0.0))";
        if (fn == "bor") return "mdBool(("+a[0]+" != 0.0) || ("+a[1]+" != 0.0))";
        if (fn == "bnot") return "mdBool(" + a[0] + " == 0.0)";
        if (fn == "mod" || fn == "fmod") return "mdMod(" + a[0] + "," + a[1] + ")";
        if (fn == "frac") return "fract(" + a[0] + ")";
        if (fn == "invsqrt") return "(" + a[0] + ">0.0 ? inversesqrt(" + a[0] + ") : 0.0)";
        if (fn == "sigmoid") return "(1.0/(1.0+exp(clamp(-(" + a[0] + ")*(" + a[1] + "),-80.0,80.0))))";
        if (fn == "mix" || fn == "lerp") return "mix(" + a[0] + "," + a[1] + "," + a[2] + ")";
        if (fn == "sqr") return "((" + a[0] + ")*(" + a[0] + "))";
        if (fn == "int") return "trunc(" + a[0] + ")";
        if (fn == "sign") return "sign(" + a[0] + ")";
        if (fn == "sqrt") return "sqrt(max(0.0," + a[0] + "))";
        if (fn == "pow") return "mdPow(" + a[0] + "," + a[1] + ")";
        if (fn == "log") return "(" + a[0] + ">0.0 ? log(" + a[0] + ") : 0.0)";
        if (fn == "log10") return "(" + a[0] + ">0.0 ? log(" + a[0] + ")*0.434294482 : 0.0)";
        if (fn == "atan2") return "atan(" + a[0] + "," + a[1] + ")";
        if (fn == "clamp") return "clamp(" + a[0] + ",min(" + a[1] + "," + a[2] +
                                      "),max(" + a[1] + "," + a[2] + "))";
        std::string result = fn + "(";
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (i) result += ",";
            result += a[i];
        }
        return result + ")";
    };
    std::ostringstream out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto& n = names[i];
        std::string source = "mesh.values[" + std::to_string(i) + "].x";
        if (n == "x") source = "mdWarpPosition(uv).x";
        if (n == "y") source = "mdWarpPosition(uv).y";
        if (n == "rad") source = "mdWarpRadius(uv)";
        if (n == "ang") source = "mdWarpAngle(uv)";
        out << "float v" << i << " = " << source << ";\n";
    }
    for (const auto& statement : statements_) {
        if (statement.target.empty()) continue; // no side effects on the GPU path
        std::string rhs = emit(*statement.expression);
        std::string dest = nameOf(statement.target);
        if (statement.operation == "&=" || statement.operation == "|=" || statement.operation == "~=") {
            const auto asBits = [](const std::string& s) {
                return "int(clamp(" + s + ",-2147483000.0,2147483000.0))";
            };
            const char* op = statement.operation == "~=" ? "^" : statement.operation == "&=" ? "&" : "|";
            rhs = "float((" + asBits(dest) + ") " + op + " (" + asBits(rhs) + "))";
        } else if (statement.operation == "/=") rhs = "mdDiv(" + dest + "," + rhs + ")";
        else if (statement.operation == "%=") rhs = "mdIntMod(" + dest + "," + rhs + ")";
        else if (statement.operation != "=") {
            rhs = "(" + dest + statement.operation.substr(0,1) + "(" + rhs + "))";
        }
        out << dest << " = mdClean(" << rhs << ");\n";
    }
    glsl = out.str();
    error.clear();
    return true;
}
