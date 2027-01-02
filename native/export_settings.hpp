#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <algorithm>

namespace captureiq {
inline QString defaultExportDirectory(){
    auto movies=QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if(movies.isEmpty())movies=QDir::homePath();
    return QDir(movies).filePath("CaptureIQ Exports");
}
enum class ExportEditor { Resolve, Premiere, FinalCut };
inline constexpr int maxExportHandleSeconds=300;
struct ExportSettings {
    QString directory=defaultExportDirectory();
    bool video=true;
    bool xml=true;
    bool autoReels=false;
    bool keepRaw=true;
    ExportEditor editor=ExportEditor::Resolve;
    int preRoll=5;
    int postRoll=5;
    bool operator==(const ExportSettings& other)const{
        return directory==other.directory&&video==other.video&&xml==other.xml&&
               autoReels==other.autoReels&&keepRaw==other.keepRaw&&editor==other.editor&&preRoll==other.preRoll&&postRoll==other.postRoll;
    }
};
enum class ExportPathError { None, InvalidDirectory, InvalidOptions, ConfigWrite };
inline QString exportEditorId(ExportEditor editor){
    switch(editor){
        case ExportEditor::Premiere:return QStringLiteral("premiere");
        case ExportEditor::FinalCut:return QStringLiteral("final-cut");
        default:return QStringLiteral("resolve");
    }
}
inline ExportEditor exportEditorFromId(const QString& id){
    if(id==QStringLiteral("premiere"))return ExportEditor::Premiere;
    if(id==QStringLiteral("final-cut"))return ExportEditor::FinalCut;
    return ExportEditor::Resolve;
}
inline ExportSettings loadExportSettings(const QString& configPath){
    ExportSettings settings;
    if(configPath.isEmpty())return settings;
    QFile file(configPath);
    if(!file.open(QIODevice::ReadOnly))return settings;
    const auto json=QJsonDocument::fromJson(file.readAll()).object();
    const auto path=json.value("directory").toString();
    // Preserve disconnected external volumes; never probe them on OBS startup.
    if(!path.isEmpty()&&QDir::isAbsolutePath(path))settings.directory=QDir::cleanPath(path);
    settings.video=json.value("video").toBool(settings.video);
    settings.xml=json.value("xml").toBool(settings.xml);
    settings.autoReels=json.value("autoReels").toBool(false);
    settings.keepRaw=json.value("keepRaw").toBool(true);
    if(!settings.video&&!settings.xml)settings.video=true;
    if(!settings.video)settings.autoReels=false;
    settings.editor=exportEditorFromId(json.value("editor").toString());
    settings.preRoll=std::clamp(json.value("preRoll").toInt(settings.preRoll),0,maxExportHandleSeconds);
    settings.postRoll=std::clamp(json.value("postRoll").toInt(settings.postRoll),0,maxExportHandleSeconds);
    return settings;
}
inline ExportPathError saveExportSettings(const QString& configPath,const ExportSettings& settings,bool validateDirectory){
    const auto& path=settings.directory;
    if(path.isEmpty()||!QDir::isAbsolutePath(path))return ExportPathError::InvalidDirectory;
    if((!settings.video&&!settings.xml)||(settings.autoReels&&!settings.video)||settings.preRoll<0||settings.postRoll<0||
       settings.preRoll>maxExportHandleSeconds||settings.postRoll>maxExportHandleSeconds)
        return ExportPathError::InvalidOptions;
    // A changed destination must be writable. Changing options for a previously
    // saved, temporarily disconnected drive must not require reconnecting it.
    if(validateDirectory){
        if(!QFileInfo(path).isDir())return ExportPathError::InvalidDirectory;
        QTemporaryFile probe(QDir(path).filePath(".captureiq-write-test-XXXXXX"));
        if(!probe.open())return ExportPathError::InvalidDirectory;
    }
    if(configPath.isEmpty()||!QDir().mkpath(QFileInfo(configPath).absolutePath()))
        return ExportPathError::ConfigWrite;
    QSaveFile file(configPath);
    if(!file.open(QIODevice::WriteOnly))return ExportPathError::ConfigWrite;
    const auto bytes=QJsonDocument(QJsonObject{
        {"directory",QDir::cleanPath(path)},{"video",settings.video},{"xml",settings.xml},
        {"autoReels",settings.autoReels},{"keepRaw",settings.keepRaw},{"editor",exportEditorId(settings.editor)},{"preRoll",settings.preRoll},{"postRoll",settings.postRoll}
    }).toJson();
    if(file.write(bytes)!=bytes.size()||!file.commit())return ExportPathError::ConfigWrite;
    return ExportPathError::None;
}
}
