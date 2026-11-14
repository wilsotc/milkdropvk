#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// A deliberately limited, compiled EEL-like expression evaluator. This is NOT
// the original MilkDrop/NSEEL engine. Unsupported syntax fails compilation.
class PresetProgram {
public:
    using Variables = std::unordered_map<std::string, double>;

    bool compile(std::string_view source, std::string& error);
    void execute(Variables& variables) const;
    bool empty() const { return statements_.empty(); }

private:
    struct Node {
        enum class Kind { Number, Variable, Unary, Binary, Function } kind = Kind::Number;
        double number = 0.0;
        std::string name;
        std::vector<std::unique_ptr<Node>> args;
    };
    struct Statement {
        std::string target;
        std::string operation;
        std::unique_ptr<Node> expression;
    };

    static double evaluate(const Node& expression, const Variables& variables);
    std::vector<Statement> statements_;
};
