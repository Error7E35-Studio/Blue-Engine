// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "MainWindow.h"
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QStatusBar>
#include <QSysInfo>
#include <QThread>
#include <QTimer>

namespace bpcqt {
MainWindow::MainWindow(const QString& root, const QStringList& extensions):extra(extensions),refreshing(false),busy(false) {
    setWindowTitle(QString::fromUtf8("Blue Engine BPC — Qt 工程生成器"));
    resize(920,760);
    QWidget* page=new QWidget(this); setCentralWidget(page); QVBoxLayout* layout=new QVBoxLayout(page);
    QLabel* title=new QLabel(QString::fromUtf8("<h2>Blue Engine Project Creator</h2>选择目标配置，生成独立工程。")); layout->addWidget(title);
    QHBoxLayout* rootRow=new QHBoxLayout;
    QLineEdit* path=new QLineEdit(root); path->setReadOnly(true);
    QPushButton* browse=new QPushButton(QString::fromUtf8("选择引擎目录…")); rootRow->addWidget(path); rootRow->addWidget(browse); layout->addLayout(rootRow);
    form=new QFormLayout; layout->addLayout(form);
    branch=new QComboBox; form->addRow(QString::fromUtf8("引擎分支"),branch);
    host=new QComboBox; host->addItem(hostId(),hostId()); host->setEnabled(false); form->addRow(QString::fromUtf8("当前宿主操作系统"),host);
    QLabel* bitness=new QLabel(QString::fromUtf8("BPC 程序：%1 位 · 宿主 CPU：%2 · 程序位数不限制目标架构")
        .arg(sizeof(void*)*8).arg(QSysInfo::currentCpuArchitecture())); bitness->setWordWrap(true); form->addRow(bitness);
    const QStringList keys={"os","arch","distro","toolchain","backend","configuration","scope"};
    const QStringList labels={QString::fromUtf8("目标操作系统"),QString::fromUtf8("目标 CPU 架构"),QString::fromUtf8("Linux 发行版"),QString::fromUtf8("开发工具链"),QString::fromUtf8("工程生成后端"),QString::fromUtf8("构建配置"),QString::fromUtf8("工程生成范围")};
    for(int i=0;i<keys.size();++i) {
        QComboBox* combo=new QComboBox; dimensions[keys[i]]=combo; form->addRow(labels[i],combo);
        connect(combo,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int){if(!refreshing) refresh();});
    }
    QHBoxLayout* buttons=new QHBoxLayout;
    QPushButton* reload=new QPushButton(QString::fromUtf8("重新加载扩展"));
    validateButton=new QPushButton(QString::fromUtf8("检查生成计划")); generateButton=new QPushButton(QString::fromUtf8("生成工程"));
    validateButton->setObjectName("bpcValidate"); generateButton->setObjectName("bpcGenerate");
    buttons->addWidget(reload); buttons->addStretch(); buttons->addWidget(validateButton); buttons->addWidget(generateButton); layout->addLayout(buttons);
    log=new QPlainTextEdit; log->setReadOnly(true); log->setPlaceholderText(QString::fromUtf8("生成结果、依赖检查及错误日志")); layout->addWidget(log,1);
    connect(branch,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int){if(!refreshing) refresh();});
    connect(validateButton,&QPushButton::clicked,this,[this]{run(true);});
    connect(generateButton,&QPushButton::clicked,this,[this]{run(false);});
    auto load=[this,path](const QString& chosen) {
        generateButton->setEnabled(false); validateButton->setEnabled(false);
        try {
            std::unique_ptr<Workspace> candidate(new Workspace(chosen)); candidate->reload(extra); workspace=std::move(candidate);
            path->setText(workspace->root()); refreshing=true; branch->clear();
            for(auto i=workspace->branches.cbegin();i!=workspace->branches.cend();++i) branch->addItem(qs(i.value().str("label",ss(i.key()))),i.key());
            refreshing=false; refresh();
            log->appendPlainText(QString::fromUtf8("已加载 %1 个目标组合、%2 个后端。仅生成工程，不执行引擎构建。") .arg(workspace->targets.size()).arg(workspace->backends.size()));
        } catch(const std::exception& e) {refreshing=false; workspace.reset(); log->appendPlainText(QString::fromUtf8(e.what()));}
    };
    connect(browse,&QPushButton::clicked,this,[this,path,load]{QString dir=QFileDialog::getExistingDirectory(this,QString::fromUtf8("选择 Blue Engine 根目录"),path->text()); if(!dir.isEmpty()) load(dir);});
    connect(reload,&QPushButton::clicked,this,[path,load]{load(path->text());});
    load(root);
}
void MainWindow::refresh() {
    if(!workspace || refreshing) return;
    refreshing=true;
    QList<bpc::Value> candidates;
    QStringList allowed=strings(workspace->branches[branch->currentData().toString()].get("targets"));
    for(const QString& id:allowed) if(workspace->targets.contains(id) && strings(workspace->targets[id].get("hosts")).contains(hostId())) candidates<<workspace->targets[id];
    for(const QString& key:QStringList{"os","arch","distro","toolchain","backend","configuration","scope"}) {
        QComboBox* combo=dimensions[key]; QString previous=combo->currentData().toString(); QStringList values;
        for(const bpc::Value& v:candidates) {
            if(key=="configuration") values<<strings(v.get("configurations"));
            else if(key=="scope") values<<strings(v.get("scopes"));
            else values<<qs(v.str(ss(key)));
        }
        values.removeDuplicates(); combo->clear();
        for(const QString& value:values) {
            QString label=value;
            if(key=="scope") label=value=="full"?QString::fromUtf8("完整引擎工程"):QString::fromUtf8("仅游戏工程（使用预编译 SDK）");
            if(key=="backend" && workspace->backends.contains(value)) label=qs(workspace->backends[value].str("label",ss(value)));
            combo->addItem(label,value);
        }
        int index=combo->findData(previous); if(index>=0) combo->setCurrentIndex(index);
        if(key=="distro") {
            bool visible=!(values.isEmpty() || (values.size()==1 && values.first().isEmpty()));
            combo->setVisible(visible); if(form->labelForField(combo)) form->labelForField(combo)->setVisible(visible);
        }
        const QString selected=combo->currentData().toString();
        for(int i=candidates.size()-1;i>=0;--i) {
            const bpc::Value& v=candidates[i]; bool match;
            if(key=="configuration") match=strings(v.get("configurations")).contains(selected);
            else if(key=="scope") match=strings(v.get("scopes")).contains(selected);
            else match=qs(v.str(ss(key)))==selected;
            if(!match) candidates.removeAt(i);
        }
    }
    generateButton->setEnabled(candidates.size()==1); validateButton->setEnabled(candidates.size()==1);
    if(candidates.size()==1) generateButton->setProperty("target",qs(candidates[0].str("id")));
    statusBar()->showMessage(candidates.size()==1?QString::fromUtf8("就绪 · 不会调用编译器"):QString::fromUtf8("没有唯一匹配的受支持组合，请检查扩展"));
    refreshing=false;
}
void MainWindow::run(bool dryRun) {
    if(!workspace) return;
    Selection s; s.branch=branch->currentData().toString(); s.host=hostId(); s.target=generateButton->property("target").toString();
    s.configuration=dimensions["configuration"]->currentData().toString(); s.scope=dimensions["scope"]->currentData().toString();
    generateButton->setEnabled(false); validateButton->setEnabled(false);
    // Parsing/generation and external backends run off the UI thread. Only the
    // completion callback touches widgets, so logs/errors never freeze painting.
    QThread* worker=QThread::create([this,s,dryRun] {
        QStringList result; bool success=true;
        try {Plan p=workspace->plan(s); result=workspace->generate(p,dryRun);}
        catch(const std::exception& e) {success=false; result<<QString::fromUtf8(e.what());}
        QTimer::singleShot(0,this,[this,result,success] {
            setProperty("lastOperationSucceeded",success);
            log->appendPlainText(result.join('\n')); statusBar()->showMessage(success?QString::fromUtf8("完成"):QString::fromUtf8("失败，详见日志")); refresh();
        });
    });
    // Keep the window/workspace alive while a generation is active.
    busy=true; setEnabled(false);
    connect(worker,&QThread::finished,this,[this,worker]{busy=false; setEnabled(true); worker->deleteLater();});
    worker->start();
}
void MainWindow::closeEvent(QCloseEvent* event) {if(busy) event->ignore(); else QMainWindow::closeEvent(event);}
}
