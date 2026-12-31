# CaptureIQ Shorts — 0.6-dev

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

SDK-unabhängige Tests: tests/replay_test.cpp, tests/source_selection_test.cpp, tests/layout_geometry_test.cpp (C++17). Nativer macOS-/Windows-Build und Laufzeittest von 0.6-dev stehen aus.

## Grafischer Entwickler-Updater (0.6-dev)
Nur für die eigenen, privaten macOS-ARM64-Builds. Der Download bleibt vorerst manuell über GitHub Actions. Das private Repository benötigt keine zusätzlichen Zugangsdaten im Plugin.

Erstinstallation bzw. Update von älteren Ständen: scripts/CaptureIQ-Update.applescript aus diesem Repository herunterladen, mit Script Editor öffnen und auf Ausführen (▶) klicken. Ab 0.6-dev: im CaptureIQ-Dock **Updates → Update-ZIP installieren**. ZIP und exakt dazugehörige SHA-256 aus der Workflow-Zusammenfassung auswählen/einfügen. Äußeres Actions-Archiv und innere Plugin-ZIP haben unterschiedliche Prüfsummen. Eine ad-hoc-Signatur ist keine Identitäts- oder Malware-Prüfung; nur eigene, vertrauenswürdige Builds verwenden. Standardinstallation behält Quarantäne bei. Ausschließlich nach ausdrücklicher Auswahl des privaten Testmodus wird sie am verifizierten Bundle entfernt; globale macOS-Schutzfunktionen bleiben unverändert.

Der Helfer wartet auf normales OBS-Ende, ersetzt nur den bisherigen CaptureIQ-Bundle-Pfad und legt die vorige Version außerhalb des Plugin-Ordners unter CaptureIQ-backups ab. Er ändert keine Szenensammlungen und beendet OBS nicht selbst. Keine Installation mit Administratorrechten. Bei Erfolg OBS wieder öffnen. Automatisches Herunterladen und Windows-Updater sowie Developer-ID-Signierung/Notarisierung sind noch nicht implementiert.
