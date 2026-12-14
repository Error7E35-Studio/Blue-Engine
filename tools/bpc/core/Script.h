// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifndef BLUE_BPC_SCRIPT_H
#define BLUE_BPC_SCRIPT_H

// Deliberately no Qt or operating-system headers. Keep the shared language and
// dependency engine usable by the later Windows 95 / XP x64 GDI hosts.
#include <map>
#include <string>
#include <vector>
#include <stdexcept>

namespace bpc {
struct Error : std::runtime_error { explicit Error(const std::string& s) : std::runtime_error(s) {} };
struct Value {
    enum Type { Null, Boolean, Number, String, Array, Object } type;
    bool boolean;
    std::string text;
    std::vector<Value> items;
    std::map<std::string, Value> fields;
    Value() : type(Null), boolean(false) {}
    explicit Value(Type t) : type(t), boolean(false) {}
    explicit Value(const std::string& s) : type(String), boolean(false), text(s) {}
    const Value& get(const std::string& key) const;
    std::string str(const std::string& key, const std::string& fallback = "") const;
    bool flag(const std::string& key, bool fallback = false) const;
};
Value parse(const std::string& source, const std::string& filename);
std::string encode(const Value& value);
void merge(Value& destination, const Value& source);
typedef std::map<std::string, std::string> Variables;
Value expand(const Value& value, const Variables& variables);
bool matches(const Value& condition, const Variables& context);

struct Files {
    virtual ~Files() {}
    virtual std::string canonical(const std::string& path, const std::string& relativeTo) = 0;
    virtual std::string read(const std::string& path) = 0;
};
class Loader {
    Files& files;
    std::vector<std::string> stack;
    Value loadFile(const std::string& file, const std::string& base);
public:
    explicit Loader(Files& f) : files(f) {}
    Value load(const std::string& path);
};
struct Node { std::string id; std::vector<std::string> dependencies; };
std::vector<std::string> order(const std::vector<Node>& nodes);
}
#endif
