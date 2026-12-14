// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifndef BLUE_BPC_WORKSPACE_H
#define BLUE_BPC_WORKSPACE_H
#include "../core/Script.h"
#include "Host.h"
#include <QMap>
#include <QStringList>
#include <QDomDocument>

namespace bpcqt {
QString qs(const std::string& s);
std::string ss(const QString& s);
QStringList strings(const bpc::Value& value);
class Disk : public bpc::Files {
public:
    std::string canonical(const std::string& path, const std::string& relativeTo);
    std::string read(const std::string& path);
};
struct Selection {
    QString branch, host, target, configuration, scope;
};
struct Plan {
    Selection selection;
    bpc::Value target;
    QMap<QString, bpc::Value> projects;
    QStringList ordered;
    QMap<QString, QString> files, guids;
    QMap<QString, QString> libraryAbis;
    QString profile, entry;
};
class Workspace {
    QString root_;
    Disk disk;
    bpc::Value load(const QString& path);
public:
    QMap<QString, bpc::Value> targets, backends, branches;
    explicit Workspace(const QString& root);
    QString root() const {return root_;}
    void reload(const QStringList& extensions = QStringList());
    Plan plan(const Selection& selection);
    QStringList generate(const Plan& plan, bool dryRun);
};
void publish(const QString& source, const QString& destination, const QString& abi);
void verifyLibrary(const QString& source, const QString& abi);
}
#endif
