#include "../native/export_settings.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cassert>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    using namespace captureiq;
    QTemporaryDir root;
    assert(root.isValid());
    const auto config=root.filePath("config/export-settings.json");
    const auto media=root.filePath(QString::fromUtf8("Videos – Prüfung"));
    ExportSettings settings;
    assert(loadExportSettings(config)==settings);
    settings.directory=media;
    assert(saveExportSettings(config,settings,true)==ExportPathError::InvalidDirectory);
    settings.directory="relative";
    assert(saveExportSettings(config,settings,true)==ExportPathError::InvalidDirectory);
    settings.directory=media;
    assert(QDir().mkpath(media));
    assert(saveExportSettings(config,settings,true)==ExportPathError::None);
    assert(loadExportSettings(config)==settings);
    assert(QDir(media).entryList(QDir::Files|QDir::Hidden).isEmpty());
    settings.autoReels=true;settings.keepRaw=false;settings.xml=false;settings.preRoll=0;settings.postRoll=10;settings.editor=ExportEditor::Premiere;
    assert(saveExportSettings(config,settings,false)==ExportPathError::None);
    assert(loadExportSettings(config)==settings);
    settings.video=false;
    assert(saveExportSettings(config,settings,false)==ExportPathError::InvalidOptions);
    settings.xml=true;settings.editor=ExportEditor::FinalCut;
    assert(saveExportSettings(config,settings,false)==ExportPathError::InvalidOptions);
    settings.autoReels=false;
    assert(saveExportSettings(config,settings,false)==ExportPathError::None);
    assert(loadExportSettings(config)==settings);
    assert(QDir().rmdir(media));
    assert(loadExportSettings(config)==settings);
    settings.preRoll=12;
    assert(saveExportSettings(config,settings,false)==ExportPathError::None);
    assert(loadExportSettings(config)==settings);
    settings.preRoll=maxExportHandleSeconds+1;
    assert(saveExportSettings(config,settings,false)==ExportPathError::InvalidOptions);
    QFile legacy(config);
    assert(legacy.open(QIODevice::WriteOnly|QIODevice::Truncate));
    legacy.write(QJsonDocument(QJsonObject{{"directory",media}}).toJson());legacy.close();
    ExportSettings migrated; migrated.directory=media;
    assert(loadExportSettings(config)==migrated);
    assert(legacy.open(QIODevice::WriteOnly|QIODevice::Truncate));
    legacy.write(QJsonDocument(QJsonObject{{"directory","relative"},{"video",false},{"xml",false},{"editor","unknown"},{"preRoll",-1},{"postRoll",999}}).toJson());legacy.close();
    const auto invalid=loadExportSettings(config);
    assert(invalid.directory==defaultExportDirectory()&&invalid.video&&!invalid.xml&&invalid.editor==ExportEditor::Resolve);
    assert(invalid.preRoll==0&&invalid.postRoll==maxExportHandleSeconds);
}
