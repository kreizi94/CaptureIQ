# CaptureIQ Shorts — 0.7.4-dev

Experimenteller OBS-Dock-Adapter für Apple Silicon (OBS 33.1.0; Testinstallation 33.1.0-beta1), Windows x64 folgt. Der alte Bundle- und Dock-Schlüssel bleibt zur Aktualisierung erhalten.

## Bedienung
- Eine Quellenauswahl über das Dropdown, UUIDs und Originalnamen bleiben erhalten. Reine Audioquellen sind in der Liste, nicht auf der Leinwand.
- Eigene 9:16-Anordnung, ohne bestehende OBS-Szenenpositionen oder Filter zu ändern. Klick auf die Formatangabe: OBS-Aufnahmeauflösung (Standard), OBS-Basisleinwand oder manuelle Auflösung 720 × 1280, 1080 × 1920, 1440 × 2560, 2160 × 3840 und eigene Breite. Automatik nimmt die kürzere Kante (bei erweiterter Ausgabe inklusive konfigurierter Aufnahmeskalierung) und rundet bei Bedarf auf eine gerade, exakte 9:16-Auflösung. Die normalisierte Anordnung bleibt erhalten. Numerische Transformationen und Pfeiltasten verwenden die gewählte Zielauflösung. Modus und manuelle Breite werden separat pro Szenensammlung gespeichert.
- Videoquelle in der Liste oder auf der Leinwand auswählen und verschieben. Klicks wählen die vorderste sichtbare Quelle, außer ein Griff der aktuellen Auswahl wird getroffen. Beim Verschieben rasten sichtbare Kanten und Mittelpunkte an der Leinwand ein (goldene Hilfslinien, Cmd deaktiviert das Einrasten). Pfeiltasten bewegen die fokussierte Videoquelle um 1 Leinwandpixel, Shift + Pfeiltasten um 10. Acht Griffe skalieren proportional, auch wenn Teile der Quelle über die Leinwand hinausragen. Shift + Griff zieht eine Achse frei; Option/Alt + Griff schneidet zerstörungsfrei zu.
- Sichtbarkeit direkt per Checkbox in der Quellenliste, Doppelklick für Position & Größe. Rechtsklick auf die Quelle oder den Listeneintrag: Sichtbarkeit, Positionssperre, numerische Position/Größe in Leinwandpixeln und Zuschnitt in Prozent, Zentrieren, Ausrichten an Rändern und Mittelachsen, Einpassen, Ausfüllen, Zurücksetzen, Ebenenreihenfolge und Entfernen. Alle Änderungen bleiben CaptureIQ-lokal.
- Die permanenten Größen-, Zuschnitt- und Reihenfolge-Buttons entfallen; die Quellenauswahl bleibt. Kameraeigenschaften, globale OBS-Filter, Rotation und Spiegelung sind noch nicht Bestandteil dieses Editors.
- Vorschau startet pausiert. Pausieren/Verbergen beendet den Vorschau-Rendercallback und gibt Showing-Referenzen sowie Grafikressourcen frei. Die Vorschau wird aus einer begrenzten 540 × 960-Textur synchron zum OBS-Videotakt mit höchstens 60 Bildern/s in einem normalen Qt-Widget gezeichnet statt über eine separate native Swapchain. Zwei wechselnde Staging-Puffer und ereignisgesteuerte GUI-Updates vermeiden den bisherigen 40-ms-Takt. Das OBS-Log meldet alle fünf Sekunden die tatsächlich angezeigte und gerenderte Vorschau-Bildrate. Das vermeidet die native Dock-Verschiebung und ist unabhängig von der Zielauflösung. Performance und Bilddarstellung müssen auf macOS praktisch überprüft werden.
- Auswahl, Reihenfolge, normalisierte Position, Größe und Zuschnitt, freie Skalierung, Sichtbarkeit und Sperre werden im eigenen versionierten Feld der jeweiligen OBS-Szenensammlung gespeichert. Gespeichert wird über die OBS-Frontend-Save-Schnittstelle nach Bedienaktionen (nicht pro Mausbewegung). UUIDs dienen zur Wiederherstellung; fehlende Quellen werden nicht anhand ihres Namens ersetzt.
- Testmodus: keine separate Aufnahme, keine Analyse, kein Replay, kein Export.

## Build und Test
GitHub Actions → **Native macOS dock (experimental)** → Run workflow (main), anschließend neues Testartefakt installieren. Nur eigenes Build-Artefakt verwenden und ohne aktive Aufnahme testen.

1. Game, Cam (Gruppe), Shure MV7 und Discord hinzufügen; Audio darf keinen Bild-Layer erzeugen.
2. Vorschau starten. Dock schmaler und breiter ziehen, aus- und wieder eindocken, zwischen Chat und CaptureIQ wechseln; es darf keine versetzte oder überlagernde Vorschau bleiben. Auflösung automatisch oder manuell ändern (2560 × 1440 → 1440 × 2560); Anordnung muss unverändert bleiben.
3. Game auswählen, verschieben, über Eckgriffe proportional skalieren. Cam ebenso. Beide Ebenen überlappen lassen: Klick auf Cam muss sie auch bei ausgewähltem Game aktivieren. Einrasten an Rand und Mitte, Cmd-Ausnahme, Pfeiltasten sowie Sichtbarkeit per Checkbox testen.
4. Option/Alt halten und mindestens zwei Griffe ziehen; Shift für freie Skalierung testen. Ausgefüllte Quellen mit außerhalb der Leinwand liegenden Kanten müssen weiter skalierbar sein. Rechtsklick-Menü, numerische Werte, Sichtbarkeit, Sperre und Reset testen.
5. Quellenreihenfolge ändern, Vorschau pausieren und normal OBS schließen. Neustart: Quellen, Reihenfolge, Position, Skalierung und Zuschnitt sollen wiederhergestellt werden. Vorschau bleibt aus.
6. Zwischen zwei Szenensammlungen wechseln und jede Anordnung getrennt prüfen. Quelle umbenennen, löschen und erneut anlegen; keine falsche Identität übernehmen.
7. Keine zusätzliche Aufnahme oder Änderungen bestehender OBS-Szenen. Erst danach die separate Medienaufnahme implementieren.

SDK-unabhängige Tests: tests/replay_test.cpp, tests/source_selection_test.cpp, tests/layout_geometry_test.cpp (C++17). Nativer macOS-/Windows-Build und Laufzeittest von 0.7.4-dev stehen aus.

## Normaler macOS-Installer
Der Installer nutzt ausschließlich die aktuelle Benutzer-Domain und den bisherigen CaptureIQ-Bundle-Pfad. Er enthält keine Installationsskripte, deklariert OBS als zu schließende Anwendung und ersetzt das Plugin-Bundle, nicht die OBS-Szenensammlungen. Die CI prüft die tatsächliche Installation im Home-Verzeichnis des macOS-Runners. Die PKG ist eine experimentelle, noch nicht notarisierte Testversion; macOS kann eine einmalige manuelle Sicherheitsfreigabe pro Paket anfordern. Für die spätere öffentliche Distribution sind Developer-ID- und Installer-Signierung sowie Notarisierung weiterhin offen. Die frühere manuelle Skriptlösung wird nicht mehr mitgeliefert. Builds stehen direkt in GitHub Releases zur Verfügung.

## Update-Diagnose
Im OBS-Log muss `[CaptureIQ Shorts] Version check OK` erscheinen; Netzwerkfehler werden mit HTTP-Code und Fehlertext protokolliert. Die Prüfung nutzt dieselbe systemseitige TLS-Bibliothek wie OBS. Unter Plugins → Installiert wird CaptureIQ Shorts mit der installierten Versionsnummer geführt.
