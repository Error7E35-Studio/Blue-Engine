// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "Workspace.h"
#ifndef BPC_CLI_ONLY
#include "MainWindow.h"
#include <QApplication>
#include <QTimer>
#endif
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>
#include <cstdio>
#include <memory>

int main(int argc, char** argv) {
    bool cli=false;
#ifdef BPC_CLI_ONLY
    cli=true;
#else
    for(int i=1;i<argc;++i) if(QString::fromLocal8Bit(argv[i])!="--root" && (QString::fromLocal8Bit(argv[i])=="--cli" || QString::fromLocal8Bit(argv[i])=="--help" || QString::fromLocal8Bit(argv[i])=="--version")) cli=true;
#endif
    std::unique_ptr<QCoreApplication> app;
#ifndef BPC_CLI_ONLY
    if(!cli) app.reset(new QApplication(argc,argv)); else
#endif
    app.reset(new QCoreApplication(argc,argv));
    QCoreApplication::setApplicationName("bpc"); QCoreApplication::setApplicationVersion("0.1.0");
    QCoreApplication::setOrganizationName("BlueEngine");
    QCommandLineParser parser; parser.setApplicationDescription("Blue Engine Project Creator — generates projects; never builds the engine."); parser.addHelpOption(); parser.addVersionOption();
    parser.addOption(QCommandLineOption("root","Blue Engine root directory","directory"));
    parser.addOption(QCommandLineOption("extensions","Additional extension directory (repeatable)","directory"));
    parser.addOption(QCommandLineOption("cli","Use the command-line frontend"));
    parser.addOption(QCommandLineOption("list","List loaded branches, targets and backends"));
    parser.addOption(QCommandLineOption("branch","Branch identifier","id"));
    parser.addOption(QCommandLineOption("target","Exact supported target identifier","id"));
    parser.addOption(QCommandLineOption("configuration","Build configuration","name","Release"));
    parser.addOption(QCommandLineOption("scope","game or full","scope","full"));
    parser.addOption(QCommandLineOption("dry-run","Validate without writing generated projects"));
    parser.addOption(QCommandLineOption("publish","Internal: atomically publish a library with an ABI guard"));
    parser.addOption(QCommandLineOption("check-library","Internal: verify a published library ABI and hash"));
    parser.addOption(QCommandLineOption("source","Publication source","file"));
    parser.addOption(QCommandLineOption("destination","Publication destination","file"));
    parser.addOption(QCommandLineOption("abi","Publication ABI identity","identity"));
#ifndef BPC_CLI_ONLY
    parser.addOption(QCommandLineOption("preview","Save a GUI preview and exit (for frontend validation)","png"));
#endif
    parser.process(*app);
    try {
        if(parser.isSet("publish")) {
            bpcqt::publish(parser.value("source"),parser.value("destination"),parser.value("abi")); return 0;
        }
        if(parser.isSet("check-library")) {bpcqt::verifyLibrary(parser.value("source"),parser.value("abi")); return 0;}
        QString root=bpcqt::initialWorkspace(parser.value("root"));
#ifndef BPC_CLI_ONLY
        if(!cli) {
            if(root.isEmpty()) root=QDir::currentPath();
            bpcqt::MainWindow window(root,parser.values("extensions")); window.show();
            if(parser.isSet("preview")) {
                const QString file=parser.value("preview");
                QTimer* timer=new QTimer(&window);
                QObject::connect(timer,&QTimer::timeout,&window,[&window,file,timer] {
                    if(!window.isEnabled() || !window.property("lastOperationSucceeded").isValid()) return;
                    timer->stop(); QDir().mkpath(QFileInfo(file).absolutePath());
                    QCoreApplication::exit(window.grab().save(file) && window.property("lastOperationSucceeded").toBool()?0:1);
                });
                timer->start(50);
                QTimer::singleShot(100,&window,[&window]{QPushButton* button=window.findChild<QPushButton*>("bpcValidate"); if(button && button->isEnabled()) button->click(); else QCoreApplication::exit(1);});
                QTimer::singleShot(15000,&window,[]{QCoreApplication::exit(1);});
            }
            return app->exec();
        }
#endif
        if(root.isEmpty()) throw bpc::Error("Cannot find engine root; pass --root");
        bpcqt::Workspace workspace(root); workspace.reload(parser.values("extensions")); QTextStream out(stdout);
        if(parser.isSet("list")) {
            for(auto i=workspace.branches.cbegin();i!=workspace.branches.cend();++i) out<<"branch "<<i.key()<<"\n";
            for(auto i=workspace.targets.cbegin();i!=workspace.targets.cend();++i) out<<"target "<<i.key()<<" "<<bpcqt::qs(i.value().str("label"))<<"\n";
            for(auto i=workspace.backends.cbegin();i!=workspace.backends.cend();++i) out<<"backend "<<i.key()<<"\n";
            return 0;
        }
        bpcqt::Selection s; s.branch=parser.value("branch"); s.target=parser.value("target"); s.host=bpcqt::hostId();
        s.configuration=parser.value("configuration"); s.scope=parser.value("scope");
        if(s.branch.isEmpty() || s.target.isEmpty()) throw bpc::Error("Specify --branch and --target; use --list to inspect supported combinations");
        bpcqt::Plan plan=workspace.plan(s);
        out<<workspace.generate(plan,parser.isSet("dry-run")).join('\n')<<"\n";
        return 0;
    } catch(const std::exception& e) {QTextStream(stderr)<<QString::fromUtf8(e.what())<<"\n"; return 1;}
}
