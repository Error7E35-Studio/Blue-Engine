// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifndef BLUE_BPC_MAINWINDOW_H
#define BLUE_BPC_MAINWINDOW_H
#include "Workspace.h"
#include <QMainWindow>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QFormLayout>
#include <QCloseEvent>
#include <memory>
namespace bpcqt {
class MainWindow : public QMainWindow {
    std::unique_ptr<Workspace> workspace;
    QStringList extra;
    QComboBox *branch, *host;
    QMap<QString,QComboBox*> dimensions;
    QPlainTextEdit* log;
    QPushButton *generateButton, *validateButton;
    QFormLayout* form;
    bool refreshing, busy;
    void refresh();
    void run(bool dryRun);
    void closeEvent(QCloseEvent* event) override;
public:
    MainWindow(const QString& root, const QStringList& extensions);
};
}
#endif
