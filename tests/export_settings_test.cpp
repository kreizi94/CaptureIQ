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
    assert(loadExportDirectory(config)==defaultExportDirectory());
    assert(saveExportDirectory(config,media)==ExportPathError::InvalidDirectory);
    assert(saveExportDirectory(config,"relative")==ExportPathError::InvalidDirectory);
    assert(QDir().mkpath(media));
    assert(saveExportDirectory(config,media)==ExportPathError::None);
    assert(loadExportDirectory(config)==media);
    assert(QDir(media).entryList(QDir::Files|QDir::Hidden).isEmpty());
    assert(QDir().rmdir(media));
    assert(loadExportDirectory(config)==media);
}
