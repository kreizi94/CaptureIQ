# Technisches Fundament — Shortform zuerst

## Produktumfang
macOS (zunächst Apple Silicon) und Windows (zunächst x64); kostenloser lokaler Workflow ohne verpflichtende Cloud-API. CaptureIQ Shorts ist das erste eigenständige Plugin für 9:16. CaptureIQ Studio folgt später als eigenständiges Plugin für 16:9-Longform. Beide sollen CaptureIQ Core gemeinsam nutzen (Aufnahme, Puffer, Analyse, Marker, Spielprofile, Medien und Export-Grundlagen); eine gemeinsame Ressourcennutzung wird erst implementiert und getestet. COD Multiplayer zuerst, dann Warzone, DMZ und Battlefield 6; Universalmodus als späterer Fallback. Kein Ausbau anderer Spielprofile.

## Module und Verantwortlichkeiten

| Modul | Verantwortlichkeit | Umsetzung |
|---|---|---|
| OBS Host | Docks, Quellenliste, Session-Ereignisse, Ausgabezustand | natives C/C++ und Qt, OBS SDK |
| Recording Engine | Separate Medien, Zeitstempel, Quellidentität, Replay und Wiederherstellung | C++-Core, zunächst Source-Record-Adapter für Testzwecke |
| Live Worker | Audio-Features, VAD, OCR, Ereigniskandidaten, optionale leichte KI | separater lokaler Prozess |
| Event Store | Marker, Evidenz, Konfidenz, Quellen, Sitzungszeit, Status | SQLite, ein schreibender Dienst |
| Shortform Engine | unabhängige Kandidaten, Kontextgrenzen, Deduplizierung, Untertitel | separater Worker, Nightcut-Logik nach Prüfung |
| Layout | Ebenen, Position/Größe, Zuschnitt, Transformationen, Overlay, Vorlagen | Qt-Dock + versionierte Layoutdaten |
| Production | Clip-Jobs, Priorisierung, Rendering | lokaler Worker + FFmpeg nach Lizenzprüfung |
| Export | MP4 und editierbare Timeline, Medien/Clip-/Spurnamen | getrennte Adapter für Resolve und Premiere |
| Resource Guard | OBS-Auslastung, Encoder-/Render-Lag, Speicher- und Datenträgergrenzen | Host beobachtet, Worker drosselt oder pausiert |

OBS-Callbacks nie für langsame Inferenz, Dateiarbeit oder blockierende IPC nutzen. Bei ausgelasteter Vorschau oder Analyse Samples verwerfen; Aufnahmedaten nicht bewusst verwerfen. Ein Worker-Absturz darf nicht den OBS-Prozess beenden. Steuerung über lokale, zugriffsbeschränkte IPC; versionierte Nachrichten, Verbindungsabbruch und Neustart abfangen. Keine Netzwerkfreigabe als Standard.

## Quellen
Eine gemeinsame Quellenauswahl über das Dropdown im CaptureIQ-Dock, ohne individuelle Aufnahme-/Analyse-/Puffer-Schalter. Die gewählten Quellen sind die Grundlage für die späteren CaptureIQ-Funktionen; reine Audioquellen sind keine visuellen Ebenen. Gemeinsame OBS-Quellen-ID (Adapter muss stabile ID bereitstellen), unveränderliche interne ID und Originalname je Session. Namensänderungen während der Session als Anzeige-Metadaten dokumentieren; keine Identität aus Namen ableiten. Audio-Spurname und Quellenname getrennt speichern. Keine zweite Qualitätseinstellungsseite: OBS-Einstellungen übernehmen, technisch nicht kompatible Ableitungen transparent anzeigen, zusätzliche Encoderkosten messen. Separate Audioaufzeichnung muss Quelle, Kanalformat und Routing respektieren; keine doppelten Mischspuren als Standard.

## Zeitbasis und Puffer
Sitzungszeit in Nanosekunden, gemeinsamer monotoner Ursprung, Abbildung von Video-PTS und Audio-Sample-Zeit auf dieselbe Zeitachse. Neustart, Pause, Diskontinuität und Drift explizit dokumentieren. Puffer nach Zeit und Speicher begrenzen; geplante Clips fixieren Segmente vor Löschung. Dateireferenzen und tatsächliche dekodierbare Bereiche berücksichtigen (Keyframes, Audio-Vorlauf, Containerabschluss). Bei fehlender Quelle oder Lücke keinen vermeintlich vollständigen Clip exportieren. Der erste Core prüft nur Metadatenabdeckung; der Medienadapter, Dateisicherung und Driftkorrektur fehlen noch.

Erste Integration: vorhandenen Source-Record-Replay speichern und nach gemeinsamen Zeitgrenzen schneiden; danach ein eigener Ringbuffer, sofern Messwerte den Aufwand rechtfertigen. Keine Zusage, dass externe Einzelpuffer synchron sind.

## Live- und Postverarbeitung
Live zunächst billige Audio-Features, einfache OCR und Marker aus Benutzerhotkeys. KI bei ausreichend Ressourcen, sonst später. Tiefe Bildanalyse und Transkription in separaten Prozessen nach Aufnahmestopp oder bei freier Kapazität. Keine feste Anzahl von Shorts; Qualitätsschwellen, Überlappungsprüfung und Nutzerreview. Das Betriebssystem meldet tatsächliche Hardware und Fähigkeiten; Modellwahl ist ein austauschbarer Backend-Adapter. Inferenz/Rendering standardmäßig hinter Aufnahme; optional während Aufnahme nur bei stabilen Messwerten. Ein nicht stoppbarer Job wird nicht ohne Prüfung gestartet.

## OBS-Oberfläche — Layout zuerst (beschlossen nach erstem Mac-Test)
Das Hauptdock ist **CaptureIQ Studio**, eine visuelle 9:16-Leinwand für die späteren Shorts. Keine Quellenauswahltabelle als Hauptansicht. Ein Zahnrad öffnet die Plugin-Einstellungen mit den drei Checkboxen pro Quelle (Aufnahme, Analyse, Puffer); keine separaten Auflösungs-, FPS- oder Encoder-Einstellungen. Ein kompaktes Ebenen-/Quellenmenü der Leinwand dient nur der Gestaltung: Quellen hinzufügen, entfernen, anordnen, sichtbar machen, sperren. Der visuelle Editor unterstützt Drag-and-drop, Skalieren, Zuschnitt, Transformationen, Ebenenreihenfolge und gespeicherte Layouts; eine optionale Vorschau kann deaktiviert werden, ohne OBS-Quellen oder deren Aufnahme abzuschalten.

Native OBS-Vorschau mit eigener, temporärer privater Komposition als Zielarchitektur. Die bestehenden OBS-Szenen, Aitum-Layouts und deren Quelltransformationen werden nicht verändert. Vor Freigabe prüfen, wie Zusammensetzung und Vorschau auf Mac/Windows sauber bereitgestellt und beim Schließen freigegeben werden; keine permanente zusätzliche Komposition bei deaktivierter Vorschau. Die Layoutdefinition ist unabhängig von der Aufnahme: normalisierte Koordinaten, Referenz auf Quellen-UUID, Z-Reihenfolge, Crop, Sichtbarkeit. Keine bloßen Platzhalter als Ersatz für die tatsächliche Videoansicht im nächsten UI-Test.

**Gruppen:** Im Testaufbau ist „Cam“ eine OBS-Gruppe mit Kamera und Overlay, keine zweite Kamera. Gruppen und ihre Kinder werden als solche dargestellt (OBS-Quelltyp und Gruppenstruktur auslesen). Die Gruppe kann bei der Gestaltung als gemeinsames Element verwendet werden; die Aufnahme soll grundsätzlich der reinen Kameraquelle und, wenn benötigt, einem separaten Overlay gelten, nicht zusätzlich derselben Kamera als Gruppenaufnahme. Die Aufnahmeauswahl darf nicht automatisch aus der Layoutauswahl entstehen. Bewusst konfigurierte Gruppenaufnahmen sind ein separater Sonderfall und müssen vor späterer Implementierung eindeutig gekennzeichnet werden. Statische Overlays möglichst als Layout-Asset erhalten, dynamische Overlays nur bei Bedarf zusätzlich erfassen und synchronisieren.

Nächster UI-Meilenstein: Einstellungen aus dem Hauptdock herauslösen, native Video-Leinwand mit mindestens Gameplay und Facecam tatsächlich anzeigen, Quellen unabhängig verschieben und Vorschau pausieren. Erst darauf folgt die produktive separate Quellenaufnahme. Bis dahin bleibt die bestehende Testversion unverändert; die Layout-Funktion ist noch nicht implementiert.

## Layout und Export
Nur Vorschau deaktivieren, niemals die Quelle selbst. Layout als versionierte Parameter auf unabhängiger 1080×1920-Ausgabeleinwand; der Shorts-Prototyp speichert Quellen-UUID, Ebenenreihenfolge, Position, Skalierung und Zuschnitt im eigenen Feld der OBS-Szenensammlung.  gerendert erst bei Bedarf. Separate Originalmedien erhalten. Gemeinsames Timeline-Modell beschreibt Medien-ID, Originalname, In/Out, Zeitbasis, Spuren, Layout, Marker & Untertitel. Editierbarer Export verweist möglichst direkt auf Originaldateien. Spurnamen ggf. über programmspezifischen Importadapter setzen; XML allein garantiert keine Übernahme aller Effekte/Spurnamen. Falls Medien aus Replay flüchtig wären, sie vor Export dauerhaft sichern. MP4 enthält die fertige Komposition. Originaldateien nie überschreiben.

## Installation und Lizenz
Native Paketierungen für Apple Silicon und Windows x64, passende OBS-Version und Architektur prüfen. Signierung/notarization und Windows-Signierung sind separate Release-Aufgaben. Lokale Worker und benötigte Bibliotheken paketieren oder über einen integrierten, optionalen Modelldownload beziehen (Größe, Lizenz, Prüfsummen, Offline-Status anzeigen). Keine obligatorische manuelle Terminalinstallation als Produktziel. System-Hardwarebeschleunigung über kompatible Backends, CPU-Fallback; keine pauschale Performancegarantie.
Nightcut ist MIT, Source Record GPL-2.0 laut bisheriger Quellcodeanalyse; für eine spätere Integration Lizenzen und Notices versionsgenau prüfen, einschließlich OBS, Qt, FFmpeg und Modellgewichten. Die genaue Distributionslizenz vor Übernahme entscheiden. Der Starter enthält ausschließlich neu geschriebenen Beispielcode.

## Entwicklungs- und Abnahmereihenfolge
1. Standalone-Metadatenkern (erste Tests vorhanden).
2. Nativer OBS-Adapter, Aufnahme von zwei Video- und separaten Audioquellen, Quellnamen, Start/Stop, Wiederherstellung.
3. Replay: lückenlose gemeinsame Medienbereiche, echte A/V-Synchronisation, Festplattenlimits, wiederholte Saves.
4. Live-Kandidaten + Ressourcenwächter; COD MP anhand annotierter Testclips.
5. Layout-Dock und editierbare Exporte, dann Shortform-Feinschnitt und Untertitel.
6. Windows-Port, Installationspakete, Cross-Platform-Testmatrix und weitere vier vereinbarte Spielprofile insgesamt.

Vorgeschlagene Zielwerte (nicht erreicht): Synchronabweichung <= 1 Bild bei 60 FPS im Testmaterial, keine zusätzliche nachhaltige OBS-Encoding-/Rendering-Verzögerung gegenüber Baseline, keine falsch deklarierte Pufferabdeckung. Erkennungsqualität an manuell markierten Ereignissen mit Precision und Recall bewerten; Zielwerte nach Baseline festlegen. Codec, 30-min-Puffer, mehrfacher Replay-Save, Start/Stop/Pause, Szenenwechsel, Quellenumbenennung, fehlender Datenträger, Worker-Absturz und 2h-Stabilitätslauf in Testmatrix aufnehmen.
