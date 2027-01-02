#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>

namespace captureiq {
enum class ExportPathError { None, InvalidDirectory, ConfigWrite };
inline QString defaultExportDirectory(){
    auto movies=QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if(movies.isEmpty())movies=QDir::homePath();
    return QDir(movies).filePath("CaptureIQ Exports");
}
inline QString loadExportDirectory(const QString& configPath){
    if(configPath.isEmpty())return defaultExportDirectory();
    QFile file(configPath);
    if(!file.open(QIODevice::ReadOnly))return defaultExportDirectory();
    const auto path=QJsonDocument::fromJson(file.readAll()).object().value("directory").toString();
    // Preserve disconnected external volumes; never probe them on OBS startup.
    return !path.isEmpty()&&QDir::isAbsolutePath(path)?QDir::cleanPath(path):defaultExportDirectory();
}
inline ExportPathError saveExportDirectory(const QString& configPath,const QString& path){
    if(path.isEmpty()||!QDir::isAbsolutePath(path)||!QFileInfo(path).isDir())
        return ExportPathError::InvalidDirectory;
    {
        QTemporaryFile probe(QDir(path).filePath(".captureiq-write-test-XXXXXX"));
        if(!probe.open())return ExportPathError::InvalidDirectory;
    }
    if(configPath.isEmpty()||!QDir().mkpath(QFileInfo(configPath).absolutePath()))
        return ExportPathError::ConfigWrite;
    QSaveFile file(configPath);
    if(!file.open(QIODevice::WriteOnly))return ExportPathError::ConfigWrite;
    const auto bytes=QJsonDocument(QJsonObject{{"directory",QDir::cleanPath(path)}}).toJson();
    if(file.write(bytes)!=bytes.size()||!file.commit())return ExportPathError::ConfigWrite;
    return ExportPathError::None;
}
}
