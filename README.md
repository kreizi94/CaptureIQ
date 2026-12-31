# CaptureIQ — Entwicklungsstand 0.6-dev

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

Grafischer macOS-Entwickler-Updater: siehe native/README.md. Automatischer Abruf und notarisiertes Release sind noch offen.
