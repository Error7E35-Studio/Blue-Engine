// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifndef BLUE_BPC_HOST_H
#define BLUE_BPC_HOST_H
#include <QString>
namespace bpcqt {
QString hostId();
QString findWorkspace(const QString& start);
QString initialWorkspace(const QString& explicitRoot);
// MSBuild expressions are relative to the generated project, not the machine
// that happened to run BPC. They work on Windows after a POSIX checkout moves.
QString msbuildPath(const QString& project, const QString& absolutePath);
QString windowsPublisher(const QString& project, const QString& workspace);
}
#endif
