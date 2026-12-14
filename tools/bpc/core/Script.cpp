// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "Script.h"
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <cstdlib>

namespace bpc {
const Value& Value::get(const std::string& key) const {
    static const Value empty;
    std::map<std::string, Value>::const_iterator i = fields.find(key);
    return i == fields.end() ? empty : i->second;
}
std::string Value::str(const std::string& key, const std::string& fallback) const {
    const Value& v = get(key);
    if (v.type == Null) return fallback;
    if (v.type != String) throw Error("Expected string: " + key);
    return v.text;
}
bool Value::flag(const std::string& key, bool fallback) const {
    const Value& v = get(key);
    if (v.type == Null) return fallback;
    if (v.type != Boolean) throw Error("Expected boolean: " + key);
    return v.boolean;
}
namespace {
class Parser {
    const std::string& s;
    std::string file;
    size_t pos;
    void fail(const std::string& message) const {
        size_t line = 1, col = 1;
        for (size_t i=0; i<pos; ++i) { if (s[i]=='\n') { ++line; col=1; } else ++col; }
        std::ostringstream o; o << file << ':' << line << ':' << col << ": " << message;
        throw Error(o.str());
    }
    void space() { while(pos<s.size() && (s[pos]==' ' || s[pos]=='\n' || s[pos]=='\r' || s[pos]=='\t')) ++pos; }
    bool take(char c) { space(); if(pos<s.size() && s[pos]==c) {++pos; return true;} return false; }
    unsigned hex4() {
        unsigned n=0;
        for(int i=0;i<4;++i) {
            if(pos==s.size()) fail("Incomplete Unicode escape");
            char c=s[pos++]; unsigned d=0;
            if(c>='0' && c<='9') d=c-'0'; else if(c>='a' && c<='f') d=c-'a'+10;
            else if(c>='A' && c<='F') d=c-'A'+10; else fail("Invalid Unicode escape");
            n=n*16+d;
        } return n;
    }
    void utf8(std::string& out, unsigned n) {
        if(n<0x80) out+=char(n);
        else if(n<0x800) {out+=char(0xc0|(n>>6)); out+=char(0x80|(n&63));}
        else if(n<0x10000) {out+=char(0xe0|(n>>12)); out+=char(0x80|((n>>6)&63)); out+=char(0x80|(n&63));}
        else {out+=char(0xf0|(n>>18)); out+=char(0x80|((n>>12)&63)); out+=char(0x80|((n>>6)&63)); out+=char(0x80|(n&63));}
    }
    std::string string() {
        if(!take('"')) fail("Expected string");
        std::string out;
        while(pos<s.size()) {
            unsigned char c=static_cast<unsigned char>(s[pos++]);
            if(c=='"') return out;
            if(c<32) fail("Control character in string");
            if(c!='\\') {out+=char(c); continue;}
            if(pos==s.size()) fail("Incomplete escape");
            c=s[pos++];
            switch(c) {
            case '"': case '\\': case '/': out+=char(c); break;
            case 'b': out+='\b'; break; case 'f': out+='\f'; break;
            case 'n': out+='\n'; break; case 'r': out+='\r'; break; case 't': out+='\t'; break;
            case 'u': {
                unsigned n=hex4();
                if(n>=0xd800 && n<=0xdbff) {
                    if(pos+2>s.size() || s.substr(pos,2)!="\\u") fail("Missing low surrogate");
                    pos+=2; unsigned low=hex4();
                    if(low<0xdc00 || low>0xdfff) fail("Invalid low surrogate");
                    n=0x10000+((n-0xd800)<<10)+(low-0xdc00);
                } else if(n>=0xdc00 && n<=0xdfff) fail("Unpaired low surrogate");
                utf8(out,n); break;
            }
            default: fail("Unknown escape");
            }
        } fail("Unterminated string"); return out;
    }
    Value value(int depth) {
        if(depth>128) fail("Nesting limit exceeded");
        space(); if(pos==s.size()) fail("Expected value");
        if(s[pos]=='"') return Value(string());
        if(take('{')) {
            Value v(Value::Object); if(take('}')) return v;
            do { std::string k=string(); if(!take(':')) fail("Expected colon");
                if(v.fields.count(k)) fail("Duplicate key: "+k);
                v.fields[k]=value(depth+1);
            } while(take(','));
            if(!take('}')) fail("Expected closing brace"); return v;
        }
        if(take('[')) {
            Value v(Value::Array); if(take(']')) return v;
            do {v.items.push_back(value(depth+1));} while(take(','));
            if(!take(']')) fail("Expected closing bracket"); return v;
        }
        const char* literals[]={"null","true","false"};
        for(int i=0;i<3;++i) if(s.compare(pos,std::string(literals[i]).size(),literals[i])==0) {
            pos+=std::string(literals[i]).size(); Value v(i==0?Value::Null:Value::Boolean); v.boolean=i==1; return v;
        }
        size_t start=pos;
        if(s[pos]=='-') ++pos;
        if(pos==s.size()) fail("Expected number");
        if(s[pos]=='0') ++pos;
        else {if(s[pos]<'1'||s[pos]>'9') fail("Invalid value"); while(pos<s.size() && s[pos]>='0' && s[pos]<='9') ++pos;}
        if(pos<s.size() && s[pos]=='.') {++pos; size_t p=pos; while(pos<s.size() && s[pos]>='0' && s[pos]<='9') ++pos; if(pos==p) fail("Invalid fraction");}
        if(pos<s.size() && (s[pos]=='e'||s[pos]=='E')) {++pos; if(pos<s.size() && (s[pos]=='+'||s[pos]=='-')) ++pos; size_t p=pos; while(pos<s.size() && s[pos]>='0' && s[pos]<='9') ++pos; if(pos==p) fail("Invalid exponent");}
        Value v(Value::Number); v.text=s.substr(start,pos-start); return v;
    }
public:
    Parser(const std::string& data, const std::string& name):s(data),file(name),pos(0) {}
    Value run() {if(s.size()>=3 && s.substr(0,3)=="\xef\xbb\xbf") pos=3; Value v=value(0); space(); if(pos!=s.size()) fail("Trailing content"); return v;}
};
std::string quote(const std::string& s) {
    std::ostringstream o; o << '"';
    for(size_t i=0;i<s.size();++i) {
        unsigned char c=static_cast<unsigned char>(s[i]);
        if(c=='"'||c=='\\') o << '\\' << char(c);
        else if(c<32) o << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(c) << std::dec;
        else o << char(c);
    } o << '"'; return o.str();
}
std::string expandedString(std::string s, const Variables& variables) {
    for(int pass=0;pass<64;++pass) {
        size_t start=s.find("${"); if(start==std::string::npos) return s;
        size_t end=s.find('}',start); if(end==std::string::npos) throw Error("Unclosed variable: "+s);
        std::string key=s.substr(start+2,end-start-2);
        Variables::const_iterator i=variables.find(key);
        if(i==variables.end()) throw Error("Undefined variable: "+key);
        s.replace(start,end-start+1,i->second);
    } throw Error("Variable expansion cycle or depth exceeded");
}
void visit(const std::string& id, const std::map<std::string, Node>& nodes,
           std::map<std::string,int>& colors, std::vector<std::string>& result, std::vector<std::string>& path) {
    if(colors[id]==2) return;
    if(colors[id]==1) {std::string s="Dependency cycle: "; for(size_t i=0;i<path.size();++i) s+=path[i]+" -> "; throw Error(s+id);}
    std::map<std::string,Node>::const_iterator n=nodes.find(id);
    if(n==nodes.end()) throw Error("Unknown dependency: "+id);
    colors[id]=1; path.push_back(id);
    for(size_t i=0;i<n->second.dependencies.size();++i) visit(n->second.dependencies[i],nodes,colors,result,path);
    path.pop_back(); colors[id]=2; result.push_back(id);
}
}
Value parse(const std::string& source, const std::string& filename) {return Parser(source,filename).run();}
std::string encode(const Value& v) {
    if(v.type==Value::Null) return "null";
    if(v.type==Value::Boolean) return v.boolean?"true":"false";
    if(v.type==Value::Number) return v.text;
    if(v.type==Value::String) return quote(v.text);
    std::string s=v.type==Value::Array?"[":"{";
    if(v.type==Value::Array) {for(size_t i=0;i<v.items.size();++i) {if(i) s+=','; s+=encode(v.items[i]);}}
    else {for(std::map<std::string,Value>::const_iterator i=v.fields.begin();i!=v.fields.end();++i) {if(i!=v.fields.begin()) s+=','; s+=quote(i->first)+":"+encode(i->second);}}
    return s+(v.type==Value::Array?"]":"}");
}
void merge(Value& a, const Value& b) {
    if(a.type==Value::Object && b.type==Value::Object) {
        for(std::map<std::string,Value>::const_iterator i=b.fields.begin();i!=b.fields.end();++i) merge(a.fields[i->first],i->second);
    } else if(a.type==Value::Array && b.type==Value::Array) a.items.insert(a.items.end(),b.items.begin(),b.items.end());
    else a=b;
}
Value expand(const Value& v, const Variables& vars) {
    Value out=v;
    if(v.type==Value::String) out.text=expandedString(v.text,vars);
    for(size_t i=0;i<out.items.size();++i) out.items[i]=expand(out.items[i],vars);
    for(std::map<std::string,Value>::iterator i=out.fields.begin();i!=out.fields.end();++i) i->second=expand(i->second,vars);
    return out;
}
bool matches(const Value& condition, const Variables& context) {
    if(condition.type==Value::Null) return true;
    if(condition.type!=Value::Object) throw Error("when must be an object");
    for(std::map<std::string,Value>::const_iterator i=condition.fields.begin();i!=condition.fields.end();++i) {
        Variables::const_iterator c=context.find(i->first);
        if(c==context.end()) throw Error("Unknown condition dimension: "+i->first);
        const Value& v=i->second; bool ok=false;
        if(v.type==Value::String) ok=v.text==c->second;
        else if(v.type==Value::Array) {for(size_t j=0;j<v.items.size();++j) {if(v.items[j].type!=Value::String) throw Error("Condition alternatives must be strings"); if(v.items[j].text==c->second) ok=true;}}
        else throw Error("Condition must be string or string array: "+i->first);
        if(!ok) return false;
    } return true;
}
Value Loader::loadFile(const std::string& file, const std::string& base) {
    const std::string path=files.canonical(file,base);
    if(stack.size()>=64 || std::find(stack.begin(),stack.end(),path)!=stack.end()) throw Error("Include cycle/depth exceeded: "+path);
    stack.push_back(path);
    try {
        Value own=parse(files.read(path),path);
        if(own.type!=Value::Object) throw Error(path+": script must be an object");
        Value out(Value::Object); const Value& includes=own.get("include");
        if(includes.type!=Value::Null && includes.type!=Value::Array) throw Error(path+": include must be an array");
        for(size_t i=0;i<includes.items.size();++i) {
            if(includes.items[i].type!=Value::String) throw Error(path+": include path must be a string");
            merge(out,loadFile(includes.items[i].text,path));
        }
        own.fields.erase("include"); merge(out,own); stack.pop_back(); return out;
    } catch(...) {stack.pop_back(); throw;}
}
Value Loader::load(const std::string& path) {stack.clear(); return loadFile(path,"");}
std::vector<std::string> order(const std::vector<Node>& nodes) {
    std::map<std::string,Node> lookup;
    for(size_t i=0;i<nodes.size();++i) {if(nodes[i].id.empty() || lookup.count(nodes[i].id)) throw Error("Empty/duplicate project id: "+nodes[i].id); lookup[nodes[i].id]=nodes[i];}
    std::map<std::string,int> colors; std::vector<std::string> out,path;
    for(size_t i=0;i<nodes.size();++i) visit(nodes[i].id,lookup,colors,out,path);
    return out;
}
}
