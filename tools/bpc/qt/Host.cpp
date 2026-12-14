// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "Host.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace bpcqt {
QString hostId() {
#if defined(Q_OS_WIN)
    return "windows";
#elif defined(Q_OS_MACOS)
    return "macos";
#elif defined(Q_OS_LINUX)
    return "linux";
#else
    return "unsupported";
#endif
}
QString findWorkspace(const QString& start) {
    QDir dir(start);
    do {
        if(QDir(dir.filePath("bpc/branches")).exists() && QDir(dir.filePath("bpc/extensions")).exists()) return dir.absolutePath();
    } while(dir.cdUp());
    return QString();
}
QString initialWorkspace(const QString& explicitRoot) {
    if(!explicitRoot.isEmpty()) return QDir::cleanPath(QFileInfo(explicitRoot).absoluteFilePath());
    const QString env=qEnvironmentVariable("BPC_ROOT");
    if(!env.isEmpty()) return QDir::cleanPath(QFileInfo(env).absoluteFilePath());
    QString root=findWorkspace(QDir::currentPath());
    if(root.isEmpty()) root=findWorkspace(QCoreApplication::applicationDirPath());
    return root;
}
QString msbuildPath(const QString& project, const QString& absolutePath) {
    QString rel=QDir(QFileInfo(project).absolutePath()).relativeFilePath(absolutePath);
    // Cross-drive paths cannot be made relocatable. Reject rather than embedding
    // a development-machine drive letter in a supposedly portable solution.
    if(QDir::isAbsolutePath(rel)) return QString();
    return "$(MSBuildThisFileDirectory)"+rel.replace('/','\\');
}
QString windowsPublisher(const QString& project, const QString& workspace) {
#ifdef Q_OS_WIN
    QString local=QCoreApplication::applicationDirPath()+"/bpc-cli.exe";
    if(QFileInfo(local).isFile()) {
        QString relative=msbuildPath(project,local);
        if(!relative.isEmpty()) return relative;
    }
#endif
    // A Linux/macOS executable cannot be executed by the generated Windows
    // project. Resolve a Windows publisher at build time, independently of the
    // BPC host's own architecture. MSBuild /p:BpcExecutable=... overrides this.
    return msbuildPath(project,workspace+"/tools/bpc/dist/bpc-qt-amd64/bpc-cli.exe");
}
}
