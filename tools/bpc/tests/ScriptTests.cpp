// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "Script.h"
#include <iostream>

static int failures=0;
static void check(bool value, const char* label) {if(!value) {++failures; std::cerr << label << '\n';}}
static void rejected(const std::string& input) {
    bool failed=false; try {bpc::parse(input,"negative.bpc");} catch(const bpc::Error&) {failed=true;} check(failed,"Invalid script accepted");
}
struct MemoryFiles : bpc::Files {
    std::map<std::string,std::string> files;
    std::string canonical(const std::string& p,const std::string&) {return p;}
    std::string read(const std::string& p) {if(!files.count(p)) throw bpc::Error("missing"); return files[p];}
};
int main() {
    using namespace bpc;
    try {
        Value v=parse("{\"s\":\"\\u4e2d\\ud83d\\ude80\",\"a\":[true,null,-1.2e+3]}","unicode.bpc");
        check(v.str("s")=="\xe4\xb8\xad\xf0\x9f\x9a\x80","Unicode decoding");
        check(encode(parse(encode(v),"roundtrip"))==encode(v),"Round trip");
        rejected("{\"a\":1,\"a\":2}"); rejected("[01]"); rejected("[1,]"); rejected("\"\\ud800\""); rejected("true false");
        MemoryFiles f; f.files["base"]="{\"variables\":{\"base\":\"dir\"},\"sources\":[\"a.cpp\"]}";
        f.files["child"]="{\"include\":[\"base\"],\"variables\":{\"name\":\"${base}/x\"},\"sources\":[\"b.cpp\"]}";
        Loader l(f); Value loaded=l.load("child"); check(loaded.get("sources").items.size()==2,"Include append");
        Variables vars; vars["base"]=loaded.get("variables").str("base"); vars["name"]=loaded.get("variables").str("name");
        check(expand(Value(std::string("${name}")),vars).text=="dir/x","Inherited variable expansion");
        vars["os"]="linux"; check(matches(parse("{\"os\":[\"linux\",\"macos\"]}","condition"),vars),"Condition alternatives");
        check(!matches(parse("{\"os\":\"windows\"}","condition"),vars),"Condition filtering");
        bool failed=false; vars["loop"]="${loop}"; try {expand(Value(std::string("${loop}")),vars);} catch(const Error&) {failed=true;} check(failed,"Variable cycle");
        f.files["base"]="{\"include\":[\"child\"]}"; failed=false;
        try {l.load("child");} catch(const Error&) {failed=true;} check(failed,"Include cycle");
        std::vector<Node> nodes; Node a; a.id="consumer"; a.dependencies.push_back("producer"); nodes.push_back(a); Node b; b.id="producer"; nodes.push_back(b);
        check(order(nodes)[0]=="producer","Dependency order");
        nodes[1].dependencies.push_back("consumer"); failed=false; try {order(nodes);} catch(const Error&) {failed=true;} check(failed,"Dependency cycle");
        nodes.pop_back(); failed=false; try {order(nodes);} catch(const Error&) {failed=true;} check(failed,"Unknown dependency");
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n'; return 1;}
    if(!failures) std::cout<<"BPC language checks passed\n";
    return failures?1:0;
}
