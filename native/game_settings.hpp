#pragma once
#include "../src/game_profile.hpp"
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
namespace captureiq {
struct GameSettings {
    QString codName,battlefieldName,source;
    bool automatic=false;
    clipcore::GameProfile manual=clipcore::GameProfile::CodMultiplayer;
    int fps=1;
    QString names(clipcore::GameProfile profile)const{
        return profile==clipcore::GameProfile::Battlefield?battlefieldName:clipcore::supported(profile)?codName:QString();
    }
};
inline GameSettings loadGameSettings(const QString& path){
    GameSettings s;QFile f(path);if(!f.open(QIODevice::ReadOnly))return s;
    const auto json=QJsonDocument::fromJson(f.readAll()).object();
    s.codName=json.value("codName").toString().left(200);s.battlefieldName=json.value("battlefieldName").toString().left(200);
    s.source=json.value("source").toString();s.automatic=json.value("automatic").toBool(false);
    const int p=json.value("manual").toInt(1);
    if(p>=1&&p<=3)s.manual=clipcore::GameProfile(p);
    s.fps=json.value("fps").toInt(1)==2?2:1;
    return s;
}
inline bool saveGameSettings(const QString& path,const GameSettings& s){
    if(path.isEmpty()||!QDir().mkpath(QFileInfo(path).absolutePath()))return false;
    QSaveFile f(path);if(!f.open(QIODevice::WriteOnly))return false;
    const auto bytes=QJsonDocument(QJsonObject{{"codName",s.codName},{"battlefieldName",s.battlefieldName},{"source",s.source},{"automatic",s.automatic},{"manual",int(s.manual)},{"fps",s.fps}}).toJson();
    return f.write(bytes)==bytes.size()&&f.commit();
}
}
