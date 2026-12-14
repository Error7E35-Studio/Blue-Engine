// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "../qt/Workspace.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <functional>

static void check(bool yes,const char* message) {if(!yes) throw bpc::Error(message);}
static void put(const QString& path,const QByteArray& data) {QDir().mkpath(QFileInfo(path).path()); QFile f(path); if(!f.open(QIODevice::WriteOnly)||f.write(data)!=data.size()) throw bpc::Error("fixture write failed");}
static QByteArray read(const QString& path) {QFile f(path); if(!f.open(QIODevice::ReadOnly)) throw bpc::Error("fixture read failed"); return f.readAll();}
static void rejects(std::function<void()> action) {bool failed=false; try {action();} catch(const bpc::Error&) {failed=true;} check(failed,"Operation should have failed");}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    try {
        QTemporaryDir tmp; check(tmp.isValid(),"temporary directory"); QString root=tmp.path();
        put(root+"/bpc/extensions/test.bpc",R"({"format":1,"backends":[{"id":"vs","driver":"msbuild"}],"targets":[{"id":"native","os":"windows","arch":"AMD64","toolchain":"v143","backend":"vs","hosts":["windows","linux","macos"],"configurations":["Release"],"scopes":["full","game"],"msbuild_platform":"x64","platform_toolset":"v143","public_libraries":{"engine":{"path":"engine/lib/public"},"sdk":{"path":"sdk/lib/public/x64"}}}]})");
        put(root+"/bpc/branches/current.bpc",R"({"id":"current","workspace":"bpc/projects/all.bpc","targets":["native"]})");
        const QByteArray workspace=R"({"projects":[{"id":"producer","kind":"static","sources":["a.cpp"],"library_set":"engine","abi":"AMD64-Release-MD"},{"id":"consumer","kind":"executable","sources":["b.cpp"],"link_dependencies":["producer"]}],"scopes":{"full":["consumer"],"game":["consumer"]}})";
        put(root+"/bpc/projects/all.bpc",workspace); put(root+"/a.cpp","int a(){return 1;}\n"); put(root+"/b.cpp","int main(){return 0;}\n");
        QTextStream(stderr)<<"load fixture\n";
        bpcqt::Workspace ws(root); ws.reload(); bpcqt::Selection s; s.branch="current"; s.host=bpcqt::hostId(); s.target="native"; s.configuration="Release"; s.scope="full";
        QTextStream(stderr)<<"plan fixture\n";
        bpcqt::Plan p=ws.plan(s); check(p.ordered.first()=="producer","producer precedes consumer");
        QTextStream(stderr)<<"dry run\n";
        ws.generate(p,true); check(!QFileInfo::exists(p.entry),"dry run must not write");
        QTextStream(stderr)<<"generate\n";
        ws.generate(p,false);
        QByteArray project=read(p.files["producer"]); check(project.contains("BpcPublishLibrary") && project.contains("AfterTargets=\"Build\""),"publication target");
        check(!project.contains(root.toUtf8()) && !project.contains(QDir::toNativeSeparators(root).toUtf8()),"generated project must not contain host absolute root");
        check(project.contains("$(BpcExecutable)") && project.contains("bpc-cli.exe"),"Windows publication must use a Windows executable on every host");
        check(project.contains("engine\\lib\\public"),"engine mapping"); check(!project.contains("sdk\\lib\\public"),"library sets must stay isolated");
        check(read(p.files["consumer"]).contains("producer.bpc.vcxproj"),"generated reference");
        QTextStream(stderr)<<"negative cases\n";
        s.target="unsupported"; rejects([&]{ws.plan(s);}); s.target="native";
        s.configuration="Debug"; rejects([&]{ws.plan(s);}); s.configuration="Release";
        QByteArray cycle=workspace; cycle.replace("\"sources\":[\"a.cpp\"]","\"dependencies\":[\"consumer\"],\"sources\":[\"a.cpp\"]"); put(root+"/bpc/projects/all.bpc",cycle); rejects([&]{ws.plan(s);});
        put(root+"/bpc/projects/all.bpc",workspace);
        QTextStream(stderr)<<"publication\n";
        put(root+"/artifact.lib","test artifact");
        bpcqt::publish(root+"/artifact.lib",root+"/engine/lib/public/test.lib","AMD64-Release-MD");
        bpcqt::verifyLibrary(root+"/engine/lib/public/test.lib","AMD64-Release-MD");
        check(read(root+"/engine/lib/public/test.lib")=="test artifact","publication copies bytes");
        rejects([&]{bpcqt::publish(root+"/artifact.lib",root+"/engine/lib/public/test.lib","x86-Debug-MT");});
        check(read(root+"/engine/lib/public/test.lib")=="test artifact","ABI rejection preserves existing library");
        rejects([&]{bpcqt::publish(root+"/missing.lib",root+"/engine/lib/public/test.lib","AMD64-Release-MD");});
        put(root+"/engine/lib/public/test.lib","changed outside BPC");
        rejects([&]{bpcqt::verifyLibrary(root+"/engine/lib/public/test.lib","AMD64-Release-MD");});
        QByteArray outside=workspace; outside.replace("\"a.cpp\"","\"../outside.cpp\""); put(root+"/bpc/projects/all.bpc",outside);
        rejects([&]{ws.generate(ws.plan(s),true);});
        QTextStream(stdout)<<"BPC workspace, generation and publication checks passed\n"; return 0;
    } catch(const std::exception& e) {QTextStream(stderr)<<e.what()<<"\n"; return 1;}
}
