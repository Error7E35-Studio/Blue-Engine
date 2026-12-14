// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "Workspace.h"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QLockFile>
#include <QProcess>
#include <QTemporaryFile>
#include <QUuid>
#include <QSet>
#include <QStandardPaths>
#include <functional>

namespace bpcqt {
QString qs(const std::string& s) {return QString::fromUtf8(s.data(),int(s.size()));}
std::string ss(const QString& s) {QByteArray b=s.toUtf8(); return std::string(b.constData(),size_t(b.size()));}
static void fail(const QString& s) {throw bpc::Error(ss(s));}
QStringList strings(const bpc::Value& v) {
    QStringList out;
    if(v.type==bpc::Value::Null) return out;
    if(v.type!=bpc::Value::Array) fail("Expected an array of strings");
    for(size_t i=0;i<v.items.size();++i) {if(v.items[i].type!=bpc::Value::String) fail("Expected a string array item"); out << qs(v.items[i].text);}
    return out;
}
static QString text(const bpc::Value& v, const char* key, const QString& fallback=QString()) {return qs(v.str(key,ss(fallback)));}
std::string Disk::canonical(const std::string& path, const std::string& relativeTo) {
    QString base=relativeTo.empty()?QDir::currentPath():QFileInfo(qs(relativeTo)).absolutePath();
    QFileInfo f(QDir(base).absoluteFilePath(qs(path)));
    if(!f.isFile()) fail("Script not found: "+f.absoluteFilePath());
    return ss(f.canonicalFilePath());
}
std::string Disk::read(const std::string& path) {
    QFile f(qs(path)); if(!f.open(QIODevice::ReadOnly)) fail(f.fileName()+": "+f.errorString());
    if(f.size()>16*1024*1024) fail("Script exceeds 16 MiB: "+f.fileName());
    QByteArray b=f.readAll(); return std::string(b.constData(),size_t(b.size()));
}
static QString safePath(const QString& root, const QString& path) {
    // Resolve existing parents as well, so a symlink cannot redirect generated files.
    QString p=QDir::cleanPath(QDir(root).absoluteFilePath(QDir::fromNativeSeparators(path)));
    QString r=QFileInfo(root).canonicalFilePath();
    if(r.isEmpty()) fail("Workspace does not exist: "+root);
    QFileInfo f(p); QString suffix;
    while(!f.exists()) {suffix="/"+f.fileName()+suffix; QFileInfo parent(f.absolutePath()); if(parent.absoluteFilePath()==f.absoluteFilePath()) fail("Invalid path: "+path); f=parent;}
    p=QDir::cleanPath(f.canonicalFilePath()+suffix);
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity cs=Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs=Qt::CaseSensitive;
#endif
    if(!p.startsWith(r+"/",cs)) fail("Path escapes workspace: "+path);
    return p;
}
static void idCheck(const QString& id) {
    if(!QRegularExpression("^[A-Za-z0-9][A-Za-z0-9_.-]*$").match(id).hasMatch()) fail("Invalid identifier: "+id);
}
static void write(const QString& path, const QByteArray& bytes) {
    if(!QDir().mkpath(QFileInfo(path).absolutePath())) fail("Cannot create directory for "+path);
    QSaveFile f(path); if(!f.open(QIODevice::WriteOnly) || f.write(bytes)!=bytes.size() || !f.commit()) fail("Cannot write "+path+": "+f.errorString());
}
static QDomDocument xmlFile(const QString& path) {
    QFile f(path); if(!f.open(QIODevice::ReadOnly)) fail("Cannot read project: "+path);
    QDomDocument doc; QString error; int line=0,column=0;
    if(!doc.setContent(&f,false,&error,&line,&column)) fail(QString("%1:%2:%3: %4").arg(path).arg(line).arg(column).arg(error));
    if(doc.documentElement().tagName()!="Project") fail("Expected MSBuild Project: "+path);
    return doc;
}
static QDomElement add(QDomDocument& doc, QDomElement parent, const QString& name, const QString& value=QString()) {
    QDomElement e=doc.createElement(name); if(!value.isNull()) e.appendChild(doc.createTextNode(value)); parent.appendChild(e); return e;
}
static void setText(QDomDocument& doc, QDomElement e, const QString& value) {
    while(!e.firstChild().isNull()) e.removeChild(e.firstChild()); e.appendChild(doc.createTextNode(value));
}
static QString guid(const QString& id) {
    QByteArray hash=QCryptographicHash::hash(id.toUtf8(),QCryptographicHash::Md5);
    return QUuid::fromRfc4122(hash).toString().toUpper();
}
Workspace::Workspace(const QString& root):root_(QFileInfo(root).canonicalFilePath()) {
    if(root_.isEmpty()) fail("Workspace not found: "+root);
}
bpc::Value Workspace::load(const QString& path) {bpc::Loader l(disk); return l.load(ss(path));}
void Workspace::reload(const QStringList& extra) {
    targets.clear(); backends.clear(); branches.clear();
    QStringList dirs; dirs << root_+"/bpc/extensions"; dirs << extra;
    QStringList scripts;
    for(const QString& dir:dirs) {
        if(!QDir(dir).exists()) fail("Extension directory not found: "+dir);
        QDirIterator it(dir,QStringList()<<"*.bpc",QDir::Files,QDirIterator::Subdirectories);
        while(it.hasNext()) scripts << it.next();
    }
    scripts.sort(); scripts.removeDuplicates();
    for(const QString& file:scripts) {
        bpc::Value doc=load(file);
        if(doc.get("format").text!="1") fail("Unsupported extension format: "+file);
        const char* sections[]={"targets","backends"};
        for(const char* section:sections) {
            const bpc::Value& a=doc.get(section);
            if(a.type!=bpc::Value::Null && a.type!=bpc::Value::Array) fail(file+": invalid "+section);
            for(const bpc::Value& v:a.items) {
                QString id=text(v,"id"); idCheck(id);
                QMap<QString,bpc::Value>& map=QString(section)=="targets"?targets:backends;
                if(map.contains(id)) fail("Duplicate extension id: "+id);
                bpc::Value item=v;
                if(QString(section)=="backends") item.fields["__directory"]=bpc::Value(ss(QFileInfo(file).absolutePath()));
                map.insert(id,item);
            }
        }
    }
    const QStringList branchFiles=QDir(root_+"/bpc/branches").entryList(QStringList()<<"*.bpc",QDir::Files,QDir::Name);
    for(const QString& f:branchFiles) {
        bpc::Value v=load(root_+"/bpc/branches/"+f); QString id=text(v,"id"); idCheck(id);
        if(branches.contains(id)) fail("Duplicate branch: "+id);
        branches.insert(id,v);
    }
    if(branches.isEmpty() || targets.isEmpty() || backends.isEmpty()) fail("No branch, target or backend extensions loaded");
    for(auto i=targets.cbegin();i!=targets.cend();++i) {
        if(!backends.contains(text(i.value(),"backend"))) fail("Target has unknown backend: "+i.key());
        strings(i.value().get("hosts")); strings(i.value().get("configurations")); strings(i.value().get("scopes"));
    }
}
Plan Workspace::plan(const Selection& s) {
    if(!branches.contains(s.branch) || !targets.contains(s.target)) fail("Unknown branch or target");
    Plan p; p.selection=s; p.target=targets[s.target];
    for(const QString& name:QStringList{s.branch,s.target,s.configuration,s.scope}) idCheck(name);
    if(s.host!=hostId()) fail("Selected host differs from the running operating system");
    if(!strings(p.target.get("hosts")).contains(s.host) || !strings(p.target.get("configurations")).contains(s.configuration)
       || !strings(p.target.get("scopes")).contains(s.scope)) fail("Unsupported host/configuration/scope combination");
    if(!strings(branches[s.branch].get("targets")).contains(s.target)) fail("Target is not supported by this branch");
    p.profile=s.branch+"-"+s.target+"-"+s.configuration+"-"+s.scope;
    p.entry=root_+"/BPC-"+p.profile+".sln";
    bpc::Value doc=load(safePath(root_,text(branches[s.branch],"workspace")));
    bpc::Variables vars;
    vars["root"]=ss(root_); vars["host"]=ss(s.host); vars["target"]=ss(s.target);
    vars["os"]=p.target.str("os"); vars["arch"]=p.target.str("arch"); vars["distro"]=p.target.str("distro");
    vars["toolchain"]=p.target.str("toolchain"); vars["backend"]=p.target.str("backend");
    vars["configuration"]=ss(s.configuration); vars["scope"]=ss(s.scope); vars["branch"]=ss(s.branch);
    vars["profile"]=ss(p.profile);
    p.target=bpc::expand(p.target,vars);
    const bpc::Value& custom=doc.get("variables");
    for(auto i=custom.fields.begin();i!=custom.fields.end();++i) {
        if(vars.count(i->first) || i->second.type!=bpc::Value::String) fail("Invalid or reserved variable: "+qs(i->first));
        vars[i->first]=i->second.text;
    }
    const bpc::Value& projects=doc.get("projects");
    if(projects.type!=bpc::Value::Array) fail("workspace projects must be an array");
    QMap<QString,bpc::Value> all;
    for(const bpc::Value& raw:projects.items) {
        if(!bpc::matches(raw.get("when"),vars)) continue;
        bpc::Value v=bpc::expand(raw,vars); QString id=text(v,"id"); idCheck(id);
        if(all.contains(id)) fail("Duplicate project: "+id);
        const bpc::Value& overrides=v.get("overrides");
        for(const bpc::Value& override:overrides.items) if(bpc::matches(override.get("when"),vars)) {
            bpc::Value settings=override; settings.fields.erase("when"); bpc::merge(v,settings);
        }
        v.fields.erase("overrides"); all[id]=v;
        QString set=text(v,"library_set"), artifact=text(v,"artifact_name");
        if(!set.isEmpty() && !artifact.isEmpty()) {
            bpc::Value mapping=p.target.get("public_libraries").get(ss(set));
            if(mapping.type!=bpc::Value::Object) fail("Missing public library mapping: "+set);
            QString artifactPath=safePath(root_,text(mapping,"path")+"/"+artifact);
            p.libraryAbis[artifactPath.toLower()]=text(v,"abi");
        }
    }
    QStringList roots=strings(doc.get("scopes").get(ss(s.scope)));
    if(roots.isEmpty()) fail("Scope contains no root projects: "+s.scope);
    std::function<void(const QString&)> collect=[&](const QString& id) {
        if(p.projects.contains(id)) return;
        if(!all.contains(id)) fail("Missing or unsupported project: "+id);
        p.projects[id]=all[id];
        QStringList deps=strings(all[id].get("dependencies")); deps << strings(all[id].get("link_dependencies"));
        if(s.scope=="full") deps << strings(all[id].get("source_dependencies"));
        for(const QString& dep:deps) collect(dep);
    };
    for(const QString& id:roots) collect(id);
    std::vector<bpc::Node> nodes;
    QSet<QString> outputPaths;
    for(auto i=p.projects.cbegin();i!=p.projects.cend();++i) {
        bpc::Node n; n.id=ss(i.key());
        QStringList deps=strings(i.value().get("dependencies")); deps << strings(i.value().get("link_dependencies"));
        if(s.scope=="full") deps << strings(i.value().get("source_dependencies"));
        for(const QString& d:deps) n.dependencies.push_back(ss(d)); nodes.push_back(n);
        QString source=text(i.value(),"template"); QString output;
        if(!source.isEmpty()) {
            if(!strings(i.value().get("template_targets")).contains(s.target)) fail("Template is not declared for target: "+i.key());
            QString file=safePath(root_,source); if(!QFileInfo::exists(file)) fail("Missing template: "+file);
            QDomDocument xml=xmlFile(file);
            QDomNodeList configurations=xml.elementsByTagName("ProjectConfiguration"); bool found=false;
            QString cfg=s.configuration+"|"+text(p.target,"msbuild_platform");
            for(int j=0;j<configurations.size();++j) if(configurations.at(j).toElement().attribute("Include")==cfg) found=true;
            if(!found) fail("Template lacks configuration "+cfg+": "+file);
            output=QFileInfo(file).path()+"/"+QFileInfo(file).completeBaseName()+"."+p.profile+".bpc.vcxproj";
            QDomNodeList ids=xml.elementsByTagName("ProjectGuid");
            if(ids.isEmpty()) fail("Template lacks ProjectGuid: "+file);
            p.guids[i.key()]=ids.at(0).toElement().text().toUpper();
        } else {
            if(text(i.value(),"kind").isEmpty()) fail("Project requires kind or template: "+i.key());
            output=safePath(root_,"bpc/generated/"+p.profile+"/"+i.key()+".bpc.vcxproj");
            p.guids[i.key()]=guid(s.branch+"/"+i.key());
        }
        if(outputPaths.contains(output.toLower())) fail("Duplicate generated project path: "+output);
        outputPaths.insert(output.toLower()); p.files[i.key()]=output;
        QString set=text(i.value(),"library_set");
        if(!set.isEmpty() && p.target.get("public_libraries").get(ss(set)).type!=bpc::Value::Object) fail("No explicit public library mapping: "+set+" / "+s.target);
    }
    for(const std::string& id:bpc::order(nodes)) p.ordered << qs(id);
    return p;
}

static QString winPath(QString p) {return p.replace('/','\\');}
static QString list(const bpc::Value& v) {return strings(v).join(';');}
static QString relative(const QString& project, const QString& file) {return winPath(QDir(QFileInfo(project).path()).relativeFilePath(file));}

QStringList Workspace::generate(const Plan& p, bool dryRun) {
    const bpc::Value& backend=backends[text(p.target,"backend")];
    QString driver=text(backend,"driver");
    if(driver=="process") {
        // Stable JSON protocol for independently installable generator backends.
        QString executable=text(backend,"executable");
        if(executable.isEmpty()) fail("External backend requires an executable");
        if(QDir::isRelativePath(executable)) {
            if(executable.contains('/') || executable.contains('\\')) executable=QDir(text(backend,"__directory")).absoluteFilePath(QString(executable).replace('\\','/'));
            else executable=QStandardPaths::findExecutable(executable);
        }
        if(executable.isEmpty() || !QFileInfo(executable).isExecutable()) fail("External backend executable is missing or not executable: "+text(backend,"executable"));
        if(dryRun) return QStringList()<<"External backend validated: "+text(backend,"id");
        bpc::Value request(bpc::Value::Object); request.fields["format"].type=bpc::Value::Number; request.fields["format"].text="1";
        request.fields["root"]=bpc::Value(ss(root_)); request.fields["target"]=p.target;
        request.fields["profile"]=bpc::Value(ss(p.profile)); request.fields["projects"].type=bpc::Value::Array;
        for(const QString& id:p.ordered) request.fields["projects"].items.push_back(p.projects[id]);
        QTemporaryFile f; if(!f.open()) fail("Cannot create backend request");
        f.write(bpc::encode(request).c_str()); f.flush();
        QProcess process; QStringList args=strings(backend.get("arguments")); args << "--bpc-request" << f.fileName();
        process.setWorkingDirectory(root_); process.start(executable,args);
        if(!process.waitForStarted() || !process.waitForFinished(300000)) {process.kill(); process.waitForFinished(); fail("Backend failed/timed out: "+QString::fromUtf8(process.readAllStandardError()));}
        if(process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0) fail("Backend error: "+QString::fromUtf8(process.readAllStandardError()));
        return QStringList()<<QString::fromUtf8(process.readAllStandardOutput());
    }
    if(driver!="msbuild") fail("Unsupported backend driver: "+driver);
    QStringList log;
    QMap<QString,QByteArray> outputs;
    const QString config=p.selection.configuration;
    const QString platform=text(p.target,"msbuild_platform");
    const QString condition="'$(Configuration)|$(Platform)'=='"+config+"|"+platform+"'";
    for(const QString& id:p.ordered) {
        const bpc::Value v=p.projects[id];
        QString source=text(v,"template"), path=p.files[id];
        const QString out=msbuildPath(path,root_+"/bpc/out/"+p.selection.branch+"-"+p.selection.target+"/"+config)+"\\";
        QDomDocument doc;
        if(!source.isEmpty()) doc=xmlFile(safePath(root_,source));
        else {
            QDomElement root=doc.createElement("Project"); root.setAttribute("DefaultTargets","Build"); root.setAttribute("xmlns","http://schemas.microsoft.com/developer/msbuild/2003"); doc.appendChild(root);
            QDomElement group=add(doc,root,"ItemGroup"); group.setAttribute("Label","ProjectConfigurations");
            QDomElement cfg=add(doc,group,"ProjectConfiguration"); cfg.setAttribute("Include",config+"|"+platform);
            add(doc,cfg,"Configuration",config); add(doc,cfg,"Platform",platform);
            group=add(doc,root,"PropertyGroup"); group.setAttribute("Label","Globals"); add(doc,group,"ProjectGuid",p.guids[id]);
            QDomElement imp=add(doc,root,"Import"); imp.setAttribute("Project","$(VCTargetsPath)\\Microsoft.Cpp.Default.props");
            group=add(doc,root,"PropertyGroup"); group.setAttribute("Label","Configuration");
            const QString kind=text(v,"kind");
            QMap<QString,QString> kinds; kinds["static"]="StaticLibrary"; kinds["shared"]="DynamicLibrary"; kinds["executable"]="Application"; kinds["utility"]="Utility";
            if(!kinds.contains(kind)) fail("Unknown project kind: "+kind);
            add(doc,group,"ConfigurationType",kinds[kind]); add(doc,group,"PlatformToolset",text(p.target,"platform_toolset"));
            imp=add(doc,root,"Import"); imp.setAttribute("Project","$(VCTargetsPath)\\Microsoft.Cpp.props");
            group=add(doc,root,"ItemGroup");
            QStringList files=strings(v.get("sources"));
            for(const QString& dir:strings(v.get("source_directories"))) {
                QDirIterator it(safePath(root_,dir),QStringList()<<"*.cpp"<<"*.c"<<"*.cc"<<"*.cxx"<<"*.h"<<"*.hpp"<<"*.rc"<<"*.asm",QDir::Files,QDirIterator::Subdirectories);
                while(it.hasNext()) files << QDir(root_).relativeFilePath(it.next());
            }
            files.sort(); files.removeDuplicates(); bool masm=false;
            for(const QString& f:files) {
                QString full=safePath(root_,f); if(!QFileInfo(full).isFile()) fail("Source not found: "+full);
                QString ext=QFileInfo(f).suffix().toLower(); QString tag="ClCompile";
                if(ext=="h"||ext=="hpp") tag="ClInclude";
                else if(ext=="rc") tag="ResourceCompile";
                else if(ext=="asm") {tag="MASM"; masm=true;}
                QDomElement e=add(doc,group,tag); e.setAttribute("Include",relative(path,full));
            }
            if(masm) {imp=add(doc,root,"Import"); imp.setAttribute("Project","$(VCTargetsPath)\\BuildCustomizations\\masm.props");}
            imp=add(doc,root,"Import"); imp.setAttribute("Project","$(VCTargetsPath)\\Microsoft.Cpp.targets");
            if(masm) {imp=add(doc,root,"Import"); imp.setAttribute("Project","$(VCTargetsPath)\\BuildCustomizations\\masm.targets");}
        }
        QDomElement root=doc.documentElement();
        if(v.flag("remove_legacy_vpc_checks")) {
            QDomNodeList checks=doc.elementsByTagName("PreBuildEvent");
            for(int j=0;j<checks.size();++j) {
                QDomElement command=checks.at(j).firstChildElement("Command");
                if(command.text().contains("vpc.exe -crc2")) setText(doc,command,QString());
            }
        }
        // Generated filenames must not change implicit TargetName/ProjectName.
        if(!source.isEmpty() && doc.elementsByTagName("ProjectName").isEmpty()) {
            QDomElement globals=doc.createElement("PropertyGroup");
            add(doc,globals,"ProjectName",QFileInfo(source).completeBaseName());
            root.insertBefore(globals,root.firstChild());
        }
        // Drop template project references; .bpc is the authoritative graph.
        QDomNodeList refs=doc.elementsByTagName("ProjectReference");
        while(!refs.isEmpty()) {QDomNode n=refs.at(0); n.parentNode().removeChild(n); refs=doc.elementsByTagName("ProjectReference");}
        QDomElement props=add(doc,root,"PropertyGroup"); props.setAttribute("Condition",condition);
        props.setAttribute("Label","BPC");
        add(doc,props,"OutDir",out); add(doc,props,"IntDir",out+"obj\\"+id+"\\");
        add(doc,props,"BpcConfiguration",config); add(doc,props,"BpcTarget",p.selection.target);
        QDomElement publisher=add(doc,props,"BpcExecutable",windowsPublisher(path,root_));
        publisher.setAttribute("Condition","'$(BpcExecutable)'==''");
        if(source.isEmpty()) add(doc,props,"TargetName",text(v,"output_name",id));
        if(!source.isEmpty() && doc.elementsByTagName("TargetName").isEmpty()) add(doc,props,"TargetName",QFileInfo(source).completeBaseName());
        if(!text(v,"output_directory").isEmpty()) add(doc,props,"OutDir",msbuildPath(path,safePath(root_,text(v,"output_directory")))+"\\");
        if(!text(v,"output_name").isEmpty()) add(doc,props,"TargetName",text(v,"output_name"));
        QDomElement definitions=add(doc,root,"ItemDefinitionGroup"); definitions.setAttribute("Condition",condition);
        QDomElement compiler=add(doc,definitions,"ClCompile");
        if(!v.get("include_directories").items.empty()) {QStringList dirs; for(const QString& d:strings(v.get("include_directories"))) dirs<<msbuildPath(path,safePath(root_,d)); add(doc,compiler,"AdditionalIncludeDirectories",dirs.join(';')+";%(AdditionalIncludeDirectories)");}
        if(!v.get("defines").items.empty()) add(doc,compiler,"PreprocessorDefinitions",list(v.get("defines"))+";%(PreprocessorDefinitions)");
        QStringList compileOptions=strings(p.target.get("compiler_options")); compileOptions<<strings(v.get("compiler_options"));
        if(!compileOptions.isEmpty()) add(doc,compiler,"AdditionalOptions",compileOptions.join(' ')+" %(AdditionalOptions)");
        if(!text(v,"runtime_library").isEmpty()) add(doc,compiler,"RuntimeLibrary",text(v,"runtime_library"));
        QDomElement linker=add(doc,definitions,"Link");
        QStringList linkOptions=strings(p.target.get("linker_options")); linkOptions<<strings(v.get("linker_options"));
        if(!linkOptions.isEmpty()) add(doc,linker,"AdditionalOptions",linkOptions.join(' ')+" %(AdditionalOptions)");
        if(!v.get("libraries").items.empty()) {QStringList libs; for(const QString& lib:strings(v.get("libraries"))) libs<<msbuildPath(path,safePath(root_,lib)); add(doc,linker,"AdditionalDependencies",libs.join(';')+";%(AdditionalDependencies)");}
        // Never let imported SDK templates write their librarian output straight
        // into lib/public. Publication below must finish before dependent Build.
        add(doc,add(doc,definitions,"Lib"),"OutputFile","$(OutDir)$(TargetName)$(TargetExt)");
        add(doc,linker,"OutputFile","$(OutDir)$(TargetName)$(TargetExt)");
        add(doc,linker,"ImportLibrary","$(OutDir)$(TargetName).lib");
        if(!v.get("pre_build").items.empty()) add(doc,add(doc,definitions,"PreBuildEvent"),"Command",strings(v.get("pre_build")).join("\r\n"));
        if(!v.get("post_build").items.empty()) add(doc,add(doc,definitions,"PostBuildEvent"),"Command",strings(v.get("post_build")).join("\r\n"));
        // Microsoft.Cpp.targets computes TargetPath/TargetDir during import.
        // OutDir/IntDir/TargetName must be set before that import, not merely
        // overwritten at the end of the document.
        for(QDomElement imp=root.firstChildElement("Import");!imp.isNull();imp=imp.nextSiblingElement("Import")) {
            if(imp.attribute("Project").endsWith("Microsoft.Cpp.targets")) {root.insertBefore(props,imp); break;}
        }
        QStringList deps=strings(v.get("dependencies")); deps << strings(v.get("link_dependencies"));
        if(p.selection.scope=="full") deps << strings(v.get("source_dependencies"));
        deps.removeDuplicates();
        QDomElement references=add(doc,root,"ItemGroup");
        for(const QString& dep:deps) {
            QDomElement ref=add(doc,references,"ProjectReference"); ref.setAttribute("Include",relative(path,p.files[dep]));
            add(doc,ref,"Project",p.guids[dep]);
            add(doc,ref,"LinkLibraryDependencies",strings(v.get("link_dependencies")).contains(dep)?"true":"false");
        }
        const QString executable="$(BpcExecutable)";
        QDomElement verify=add(doc,root,"Target"); verify.setAttribute("Name","BpcValidateLibraryABI"); verify.setAttribute("BeforeTargets","Link");
        QDomNodeList libraries=doc.elementsByTagName("Library");
        QStringList checkedLibraries;
        for(int j=0;j<libraries.size();++j) {
            QDomElement lib=libraries.at(j).toElement(); QString include=lib.attribute("Include");
            if(include.contains("$(") || include.contains("%(")) continue;
            QString absolute=QDir::cleanPath(QDir(QFileInfo(path).path()).absoluteFilePath(QString(include).replace('\\','/')));
            checkedLibraries << absolute;
        }
        for(const QString& library:strings(v.get("libraries"))) checkedLibraries << safePath(root_,library);
        checkedLibraries.removeDuplicates();
        for(const QString& absolute:checkedLibraries) {
            QString abi=p.libraryAbis.value(absolute.toLower());
            if(abi.isEmpty()) continue;
            QDomElement check=add(doc,verify,"Exec");
            check.setAttribute("Command","\""+executable+"\" --check-library --source \""+msbuildPath(path,absolute)+"\" --abi \""+abi+"\"");
        }
        const QString set=text(v,"library_set");
        if(!set.isEmpty()) {
            bpc::Value mapping=p.target.get("public_libraries").get(ss(set));
            const QString publicDir=msbuildPath(path,safePath(root_,text(mapping,"path")));
            const QString abi=text(v,"abi"); if(abi.isEmpty()) fail("Library producer requires an ABI identity: "+id);
            QDomElement target=add(doc,root,"Target"); target.setAttribute("Name","BpcPublishLibrary"); target.setAttribute("AfterTargets","Build");
            target.setAttribute("Condition","'$(ConfigurationType)'=='StaticLibrary' Or '$(ConfigurationType)'=='DynamicLibrary'");
            // The CLI contains the shared locked/ABI-checked publication path.
            QDomElement available=add(doc,target,"Error"); available.setAttribute("Condition","!Exists('$(BpcExecutable)')");
            available.setAttribute("Text","Windows bpc-cli.exe is missing. Deploy the Windows BPC package or set /p:BpcExecutable=path-to-bpc-cli.exe.");
            const QString command="\""+executable+"\" --publish --source \"%1\" --destination \""+publicDir+"\\%2\" --abi \""+abi+"\"";
            QDomElement e=add(doc,target,"Exec"); e.setAttribute("Condition","'$(ConfigurationType)'=='StaticLibrary'"); e.setAttribute("Command",command.arg("$(TargetPath)","$(TargetFileName)"));
            e=add(doc,target,"Exec"); e.setAttribute("Condition","'$(ConfigurationType)'=='DynamicLibrary'"); e.setAttribute("Command",command.arg("$(OutDir)$(TargetName).lib","$(TargetName).lib"));
            if(v.flag("publish_dynamic_binary")) {e=add(doc,target,"Exec"); e.setAttribute("Condition","'$(ConfigurationType)'=='DynamicLibrary'"); e.setAttribute("Command",command.arg("$(TargetPath)","$(TargetFileName)"));}
        }
        outputs[path]=doc.toByteArray(2);
        if(!source.isEmpty() && QFileInfo::exists(safePath(root_,source)+".filters")) {QFile f(safePath(root_,source)+".filters"); if(!f.open(QIODevice::ReadOnly)) fail("Cannot read filters"); outputs[path+".filters"]=f.readAll();}
        log << id+" -> "+QDir(root_).relativeFilePath(path);
    }
    QString sln="Microsoft Visual Studio Solution File, Format Version 12.00\r\n# Visual Studio Version 17\r\n# BPC generated\r\n";
    for(const QString& id:p.ordered) {
        sln+="Project(\"{8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942}\") = \""+id+"\", \""+winPath(QDir(root_).relativeFilePath(p.files[id]))+"\", \""+p.guids[id]+"\"\r\nEndProject\r\n";
    }
    sln+="Global\r\n\tGlobalSection(SolutionConfigurationPlatforms) = preSolution\r\n\t\t"+config+"|"+platform+" = "+config+"|"+platform+"\r\n\tEndGlobalSection\r\n\tGlobalSection(ProjectConfigurationPlatforms) = postSolution\r\n";
    for(const QString& id:p.ordered) for(const QString& suffix:QStringList{"ActiveCfg","Build.0"}) sln+="\t\t"+p.guids[id]+"."+config+"|"+platform+"."+suffix+" = "+config+"|"+platform+"\r\n";
    sln+="\tEndGlobalSection\r\nEndGlobal\r\n";
    outputs[p.entry]=sln.toUtf8();
    // Validate everything before touching output. Each file is committed atomically.
    for(auto i=outputs.cbegin();i!=outputs.cend();++i) {
        safePath(root_,i.key());
        if(QFileInfo::exists(i.key())) {
            QFile old(i.key()); if(!old.open(QIODevice::ReadOnly)) fail("Cannot inspect existing output: "+i.key());
            QByteArray bytes=old.readAll();
            if(i.key().endsWith(".vcxproj") && !bytes.contains("Label=\"BPC\"")) fail("Refusing to overwrite a non-BPC project: "+i.key());
            if(i.key().endsWith(".sln") && !bytes.contains("# BPC generated")) fail("Refusing to overwrite a non-BPC solution: "+i.key());
        }
    }
    if(!dryRun) {QLockFile lock(root_+"/bpc/.generation.lock"); if(!lock.tryLock(0)) fail("Another BPC generation is active"); for(auto i=outputs.cbegin();i!=outputs.cend();++i) write(i.key(),i.value());}
    log << (dryRun?"Validated entry: ":"Generated entry: ")+p.entry;
    return log;
}

void verifyLibrary(const QString& source, const QString& abi) {
    if(!QFileInfo(source).isFile()) fail("Required public library missing: "+source);
    QString marker=QFileInfo(source).absolutePath()+"/.bpc-abi/"+QFileInfo(source).fileName()+".json";
    QFile f(marker);
    if(!f.open(QIODevice::ReadOnly)) fail("No ABI manifest for "+source+"; build/publish the matching SDK first. Existing untracked libraries are not silently certified.");
    bpc::Value m=bpc::parse(ss(QString::fromUtf8(f.readAll())),ss(marker));
    if(qs(m.str("abi"))!=abi) fail("Incompatible public library ABI: "+source);
    QFile library(source); if(!library.open(QIODevice::ReadOnly)) fail("Cannot read "+source);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if(!hash.addData(&library) || QString::fromLatin1(hash.result().toHex())!=qs(m.str("sha256"))) fail("Public library changed outside BPC publication: "+source);
}

void publish(const QString& source, const QString& destination, const QString& abi) {
    if(abi.isEmpty() || abi.contains('\n')) fail("Missing/invalid ABI identity");
    QFile input(source); if(!input.open(QIODevice::ReadOnly)) fail("Publication source missing: "+source);
    QString dir=QFileInfo(destination).absolutePath();
    if(!QDir().mkpath(dir+"/.bpc-abi")) fail("Cannot create publication directory");
    QLockFile lock(dir+"/.bpc-publish.lock"); if(!lock.tryLock(30000)) fail("Public library directory is busy: "+dir);
    QString marker=dir+"/.bpc-abi/"+QFileInfo(destination).fileName()+".json";
    if(QFileInfo::exists(marker)) {
        QFile f(marker); if(!f.open(QIODevice::ReadOnly)) fail("Cannot read ABI marker");
        bpc::Value old=bpc::parse(ss(QString::fromUtf8(f.readAll())),ss(marker));
        if(qs(old.str("abi"))!=abi) fail("ABI conflict for "+destination+"; publish to a separate explicitly mapped SDK package");
    }
    QSaveFile output(destination); if(!output.open(QIODevice::WriteOnly)) fail("Cannot publish "+destination);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while(!input.atEnd()) {QByteArray block=input.read(1024*1024); if(block.isEmpty() && input.error()!=QFile::NoError) fail("Cannot read source"); hash.addData(block); if(output.write(block)!=block.size()) fail("Copy failed: "+destination);}
    bpc::Value m(bpc::Value::Object); m.fields["abi"]=bpc::Value(ss(abi)); m.fields["sha256"]=bpc::Value(ss(QString::fromLatin1(hash.result().toHex())));
    // Invalidate the old metadata first. A crash between the two commits must
    // leave an unverifiable library rather than a valid marker for stale bytes.
    if(QFileInfo::exists(marker) && !QFile::remove(marker)) fail("Cannot invalidate ABI marker: "+marker);
    if(!output.commit()) fail("Copy commit failed: "+destination);
    write(marker,QByteArray::fromStdString(bpc::encode(m)));
}
}
