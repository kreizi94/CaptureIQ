# Native OBS-Dock-Entwurf (0.2-dev)

Ziel: macOS 27.2.1 / Build 26B131, Apple Silicon, OBS 33.1.0; Patriks vorhandene Testinstallation ist 33.1.0-beta1. Windows x64 anschließend. Kein getestetes Plugin-Binary vorhanden.

Der Adapter verwendet den dokumentierten OBS-Frontend-Dock-Mechanismus und die Quell-UUID. Er listet öffentliche Eingabequellen über obs_enum_sources auf, also keine Szenen, Filter oder Übergänge als zusätzliche Aufnahmequellen. Die Spalten sind Testauswahl, nicht mit Encodern verbunden. Die Liste aktualisiert sich nur bei sichtbarem Dock (alle 1,5 s oder per Schaltfläche); die Statusanzeige liest den normalen Aufnahmestatus. Keine Netzwerkkommunikation, keine Veränderung an bestehenden Quellen, keine Dateien aus OBS, keine Encoder. Die Auswahl ist vorerst nur innerhalb der Sitzung gespeichert. Eine Entfernung einer Quelle verwirft ihre Auswahl.

## Build (Entwickler, nicht Endanwender)
Mit passenden OBS 33.1.0 SDK-CMake-Paketen (libobs und obs-frontend-api) sowie einer Qt6-Version, die zur Ziel-OBS-Binärdatei passt, und macOS Xcode/CMake:
```sh
cmake -S . -B build -DBUILD_OBS_DOCK=ON -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_PREFIX_PATH="SDK-PFADE"
cmake --build build --config Release
```
Dies ist ein experimentelles Buildziel, nicht verifiziert. Die SDK-Pfade müssen tatsächlich bereitgestellt werden. Für Release-Pakete ist das offizielle OBS-Plugin-Template eine geeignete Grundlage (https://github.com/obsproject/obs-plugintemplate); dessen Buildspec muss auf die gewählte OBS-Version abgestimmt werden. Binärformat, Frameworks, RPATH, Signierung, Installation, Aus-/Einblenden, Szenensammlungswechsel und OBS-Shutdown sind erst auf realem macOS zu prüfen. Aus diesem Quellpaket nicht direkt in OBS installieren.

## Erste Abnahme auf dem Mac
1. OBS ohne aktive Aufnahme öffnen, vorhandene Konfiguration nicht ändern.
2. Nach Installation eines tatsächlich gebauten Testpakets: neues Dock sichtbar, Originalnamen korrekt, Audio/Video-Klassifikation sinnvoll.
3. Quelle umbenennen, zwischen Szenen wechseln, Häkchen setzen, Quelle entfernen und neu anlegen: keine unerwartete Zuordnung.
4. Normale kurze OBS-Aufnahme starten/stoppen: Status wechselt, keine zusätzliche Ausgabe.
5. Dock verstecken/öffnen, OBS schließen: kein Absturz.
6. Erst dann echte, separate Aufnahme hinzufügen.

## Referenzen
https://docs.obsproject.com/reference-frontend-api
https://docs.obsproject.com/reference-core
https://docs.obsproject.com/reference-sources

## 0.3-dev: CaptureIQ Studio
Der Hauptdock enthält jetzt einen experimentellen nativen OBS-Display-Renderer für eine eigene 9:16-Anordnung; Aufnahmeauswahl über Einstellungen. Die Vorschau startet bewusst pausiert. Videoquellen/Gruppe hinzufügen, Vorschau starten, Quellen per Maus verschieben, Größe und Reihenfolge über Schaltflächen ändern. Beim Pausieren/Verbergen wird das zusätzliche Display zerstört und die Showing-Referenzen freigegeben. Keine zusätzliche Audioausgabe, kein Encoder, kein Eingriff in Szenenpositionen. Die Layoutdefinition liegt momentan in der laufenden Sitzung; dauerhafte Speicherung, Griffpunkte, Crop und exakt reproduzierbarer Export fehlen noch. Der Renderer verwendet direkte OBS-Quellenreihenfolge statt einer dauerhaft angelegten OBS-Szene. Nativer Build und Laufzeittest ausstehend; nicht während eines wichtigen Streams testen.
