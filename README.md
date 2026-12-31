# CaptureIQ — Entwicklungsstand 0.6.2-dev

CaptureIQ Shorts ist ein experimentelles natives OBS-Dock für 9:16. CaptureIQ Studio (16:9) folgt später als eigenständiges Plugin mit gemeinsamer CaptureIQ-Core-Basis. Das Produktziel ist ein kostenloser, lokaler Workflow ohne verpflichtende Cloud-API.

Aktuell: Quellenauswahl, eigenständige pausierbare Hochformat-Vorschau, Auswahlrahmen, Maus-Griffe, Zuschnitt und Speicherung je OBS-Szenensammlung. **Es findet noch keine separate Aufnahme, Analyse oder Clip-Produktion statt.** Der neue native Build und Laufzeittest sind offen.

## Entwicklung
- [Native Bedienung und Abnahme](native/README.md)
- [Architektur](docs/ARCHITEKTUR.md)
- Manueller GitHub-Actions-Workflow **Native macOS dock (experimental)** für Test-Builds; kein automatischer Build bei Push.

## SDK-unabhängige Tests
```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Der Metadatenkern prüft Pufferabdeckung ohne echte Medien, die Quellenauswahl nutzt stabile UUIDs, die Geometrietests prüfen Position, Zuschnitt und Skalierung. Der nächste Meilenstein nach der visuellen Abnahme ist die separate Medienaufnahme mit gemeinsamen Zeitstempeln. Noch kein Code aus Nightcut oder Source Record integriert.

macOS-Installation per `.pkg` aus dem privaten GitHub-Releases-Bereich. Noch nicht notarisiert. Siehe native/README.md.

## Update-Hinweis
Der Dock zeigt nur bei einem neueren veröffentlichten Build „Update verfügbar, jetzt aktualisieren“ an. Der private PKG-Download öffnet sich im Browser; dort ist die bestehende GitHub-Anmeldung erforderlich. OBS vor der Installation vollständig beenden. Die Vorschau wird beim Wechsel auf einen anderen Dock-Tab ausgesetzt und beim Zurückwechseln nur dann fortgesetzt, wenn sie vorher aktiv war.

Die Versionsprüfung liest ausschließlich `latest.json` aus dem separaten öffentlichen Repository `kreizi94/CaptureIQ-Updates`. Dieses enthält nur Version, Build und Versuch, keinen Quellcode oder Installer. Der Release-Workflow benötigt im privaten Repository das Actions-Secret `CAPTUREIQ_UPDATE_FEED_TOKEN` mit Schreibzugriff auf ausschließlich das öffentliche Metadatenrepository (Contents: Read and write). Ohne dieses Secret bleibt der private Release verfügbar, aber die Update-Erkennung wird nicht veröffentlicht.
