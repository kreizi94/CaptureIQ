# CaptureIQ Shorts — 0.6.1-dev

Experimenteller OBS-Dock-Adapter für Apple Silicon (OBS 33.1.0; Testinstallation 33.1.0-beta1), Windows x64 folgt. Der alte Bundle- und Dock-Schlüssel bleibt zur Aktualisierung erhalten.

## Bedienung
- Eine Quellenauswahl über das Dropdown, UUIDs und Originalnamen bleiben erhalten. Reine Audioquellen sind in der Liste, nicht auf der Leinwand.
- Eigene 1080 × 1920-Anordnung, ohne bestehende OBS-Szenenpositionen oder Filter zu ändern.
- Videoquelle in der Liste oder auf der Leinwand wählen. Blauer Rahmen: ziehen zum Verschieben, Eckgriffe zum proportionalen Skalieren. Die Listenauswahl hat im überlagerten Bereich Vorrang.
- **Zuschneiden** aktivieren: grüne Eck- und Kantengriffe verändern den sichtbaren Ausschnitt. Die ursprüngliche Quelle bleibt unverändert. **Zuschnitt zurücksetzen** stellt die ursprünglichen Ränder wieder her.
- Plus/Minus und Ebenenreihenfolge bleiben zusätzlich bedienbar.
- Vorschau startet pausiert. Pausieren/Verbergen zerstört das zusätzliche Display und gibt Showing-Referenzen frei.
- Auswahl, Reihenfolge, normalisierte Position, Größe und Zuschnitt werden im eigenen versionierten Feld der jeweiligen OBS-Szenensammlung gespeichert. Gespeichert wird über die OBS-Frontend-Save-Schnittstelle nach Bedienaktionen (nicht pro Mausbewegung). UUIDs dienen zur Wiederherstellung; fehlende Quellen werden nicht anhand ihres Namens ersetzt.
- Testmodus: keine separate Aufnahme, keine Analyse, kein Replay, kein Export.

## Build und Test
GitHub Actions → **Native macOS dock (experimental)** → Run workflow (main), anschließend neues Testartefakt installieren. Nur eigenes Build-Artefakt verwenden und ohne aktive Aufnahme testen.

1. Game, Cam (Gruppe), Shure MV7 und Discord hinzufügen; Audio darf keinen Bild-Layer erzeugen.
2. Vorschau starten. Dock schmaler und breiter ziehen; die sichtbare Leinwand bleibt im Hochformat.
3. Game auswählen, verschieben, über Eckgriffe proportional skalieren. Cam ebenso. Beide Ebenen überlappen lassen und gezielt per Liste wechseln.
4. Zuschneiden aktivieren, mindestens zwei Kanten verschieben und prüfen, dass nur die gewählte Quelle beschnitten wird. Reset und weitere Größenänderungen testen.
5. Quellenreihenfolge ändern, Vorschau pausieren und normal OBS schließen. Neustart: Quellen, Reihenfolge, Position, Skalierung und Zuschnitt sollen wiederhergestellt werden. Vorschau bleibt aus.
6. Zwischen zwei Szenensammlungen wechseln und jede Anordnung getrennt prüfen. Quelle umbenennen, löschen und erneut anlegen; keine falsche Identität übernehmen.
7. Keine zusätzliche Aufnahme oder Änderungen bestehender OBS-Szenen. Erst danach die separate Medienaufnahme implementieren.

SDK-unabhängige Tests: tests/replay_test.cpp, tests/source_selection_test.cpp, tests/layout_geometry_test.cpp (C++17). Nativer macOS-/Windows-Build und Laufzeittest von 0.6.1-dev stehen aus.

## Normaler macOS-Installer
Der Installer nutzt ausschließlich die aktuelle Benutzer-Domain und den bisherigen CaptureIQ-Bundle-Pfad. Er enthält keine Installationsskripte, deklariert OBS als zu schließende Anwendung und ersetzt das Plugin-Bundle, nicht die OBS-Szenensammlungen. Die CI prüft die tatsächliche Installation im Home-Verzeichnis des macOS-Runners. Die PKG ist eine experimentelle, noch nicht notarisierte Testversion; macOS kann eine einmalige manuelle Sicherheitsfreigabe pro Paket anfordern. Für die spätere öffentliche Distribution sind Developer-ID- und Installer-Signierung sowie Notarisierung weiterhin offen. Die frühere manuelle Skriptlösung wird nicht mehr mitgeliefert. Builds stehen direkt in GitHub Releases zur Verfügung.
