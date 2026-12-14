// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "../qt/Host.h"
#include "../core/Script.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QTextStream>

static void check(bool ok,const char* message) {if(!ok) throw bpc::Error(message);}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    try {
        QTemporaryDir tmp; check(tmp.isValid(),"temporary directory");
        QString root=tmp.path()+QString::fromUtf8("/引擎 with spaces");
        check(QDir().mkpath(root+"/bpc/branches"),"branches");
        check(QDir().mkpath(root+"/bpc/extensions"),"extensions");
        check(QDir().mkpath(root+"/tools/Blue.app/Contents/MacOS"),"app bundle layout");
        check(bpcqt::findWorkspace(root+"/tools/Blue.app/Contents/MacOS")==root,"Finder-style bundle root discovery");
        check(bpcqt::initialWorkspace(root)==root,"explicit root");
        QByteArray previous=qgetenv("BPC_ROOT");
#ifdef Q_OS_WIN
        qputenv("BPC_ROOT",root.toLocal8Bit());
#else
        qputenv("BPC_ROOT",root.toUtf8());
#endif
        check(bpcqt::initialWorkspace(QString())==root,"BPC_ROOT");
        if(previous.isNull()) qunsetenv("BPC_ROOT"); else qputenv("BPC_ROOT",previous);
        QString path=bpcqt::msbuildPath(root+"/module/project.bpc.vcxproj",root+"/bpc/out/Release");
        check(path=="$(MSBuildThisFileDirectory)..\\bpc\\out\\Release","relocatable MSBuild path");
        QString publisher=bpcqt::windowsPublisher(root+"/module/project.bpc.vcxproj",root);
        check(publisher.startsWith("$(MSBuildThisFileDirectory)"),"publisher cannot embed POSIX absolute path");
#ifdef Q_OS_MACOS
        check(bpcqt::hostId()=="macos","macOS detection");
#elif defined(Q_OS_LINUX)
        check(bpcqt::hostId()=="linux","Linux detection");
#elif defined(Q_OS_WIN)
        check(bpcqt::hostId()=="windows","Windows detection");
#endif
        QTextStream(stdout)<<"BPC host, bundle layout, Unicode and relocatable path checks passed\n";
        return 0;
    } catch(const std::exception& e) {QTextStream(stderr)<<e.what()<<"\n"; return 1;}
}
