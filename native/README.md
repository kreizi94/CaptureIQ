# CaptureIQ Studio — 0.4-dev

Experimenteller OBS-Dock-Adapter für macOS (Apple Silicon, OBS 33.1.0; Testinstallation 33.1.0-beta1) und später Windows x64. Der vorherige native Build wurde auf dem Mac geladen; diese Änderung muss neu gebaut und geprüft werden.

## Bedienung
- Eine Quellenauswahl: Dropdown im Dock. Bereits hinzugefügte Quellen verschwinden aus dem Dropdown; Entfernen macht sie wieder verfügbar. Originalnamen und UUIDs bleiben erhalten.
- Videoquellen und Gruppen werden auf der eigenen 1080 × 1920-Leinwand angeordnet. Reine Audioquellen sind in der Liste, aber nicht auf dem Bild. Keine individuellen Aufnahme-/Analyse-/Puffer-Häkchen.
- Die native Vorschaufläche selbst hat 9:16 und wird an die Dock-Größe angepasst. Die erste Videoebene startet weiter unten, die zweite weiter oben; beide sind frei verschiebbar.
- Eine Videoebene in der Liste auswählen, dann auf der Leinwand ziehen. Auch bei überlagernden Quellen bleibt die Listenauswahl maßgeblich. Größe und Ebenenreihenfolge über die kompakten Schaltflächen ändern.
- Vorschau startet pausiert. Pausieren/Verbergen zerstört das zusätzliche Display und gibt Showing-Referenzen frei. Die bestehende OBS-Szene wird nicht verändert.
- Testmodus: keine separate Aufnahme, keine Analyse, kein Replay, kein Export. Layout und Quellenauswahl sind nur in der Sitzung gespeichert. Visuelle Transformationsgriffe, expliziter Crop und persistente Layouts sind noch offen.

## Build und Test
GitHub Actions → **Native macOS dock (experimental)** → Run workflow (main), anschließend neues Testartefakt installieren. Archiv nur aus eigenem Build und OBS ohne aktive Aufnahme testen.

1. Game, Cam (Gruppe), Shure MV7 und Discord hinzufügen; Audio darf keinen Bild-Layer erzeugen.
2. Vorschau starten. Dock schmaler und breiter ziehen; die sichtbare Leinwand bleibt im Hochformat.
3. Game in der Liste wählen und per Maus verschieben, auch wenn Cam überlappt. Danach Cam verschieben. Größe und Reihenfolge prüfen.
4. Eine Quelle entfernen und erneut hinzufügen; keine Duplikate und keine falsch zugeordneten Audiozeilen.
5. Vorschau pausieren/fortsetzen, Dock aus-/einblenden, Szenensammlung wechseln und OBS beenden. Normale kurze OBS-Aufnahme kann zusätzlich für den Aufnahmestatus geprüft werden.
6. Erst nach Laufzeittest weitere Transformationsfunktionen und separate Medienaufnahme implementieren.

SDK-unabhängige Tests: `tests/replay_test.cpp`, `tests/source_selection_test.cpp`, `tests/layout_geometry_test.cpp` (C++17). Nativer macOS-/Windows-Build und Laufzeittest für 0.4-dev stehen aus.
