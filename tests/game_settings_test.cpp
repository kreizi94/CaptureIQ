#include "../native/game_settings.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cassert>
int main(int argc,char** argv){
 QCoreApplication app(argc,argv);QTemporaryDir d;assert(d.isValid());
 auto path=d.filePath("game-profiles.json");captureiq::GameSettings settings;
 settings.codName="cod-player";settings.battlefieldName="bf-player";settings.source="game-source";settings.automatic=true;settings.fps=2;
 assert(captureiq::saveGameSettings(path,settings));
 auto loaded=captureiq::loadGameSettings(path);
 assert(loaded.names(clipcore::GameProfile::CodMultiplayer)=="cod-player");
 assert(loaded.names(clipcore::GameProfile::CodWarzone)=="cod-player");
 assert(loaded.names(clipcore::GameProfile::Battlefield)=="bf-player");
 assert(loaded.automatic&&loaded.fps==2&&loaded.source=="game-source");
}
