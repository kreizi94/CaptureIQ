# CaptureIQ — Entwicklungsstand 0.13.5-dev

CaptureIQ Shorts ist ein experimentelles natives OBS-Dock für 9:16. CaptureIQ Studio (16:9) folgt später als eigenständiges Plugin mit gemeinsamer CaptureIQ-Core-Basis. Das Produktziel ist ein kostenloser, lokaler Workflow ohne verpflichtende Cloud-API.

Aktuell: Quellenauswahl, eigenständige pausierbare Hochformat-Vorschau im Qt-Dock, automatisch aus den OBS-Aufnahme-/Basis-Einstellungen übernommene oder manuell gewählte 9:16-Leinwandauflösung, acht sichtbare Maus-Griffe, Zuschnitt per Option, freie Skalierung per Shift, lokales Quellen-Kontextmenü, Einrasten mit Hilfslinien, Tastatursteuerung und direkte Sichtbarkeitsschalter und Speicherung je OBS-Szenensammlung. **Die Hochformat-Ausgabe folgt automatisch der globalen OBS-Aufnahme und dem OBS-Replay-Puffer.** Analyse und automatische Clip-Produktion sind noch nicht integriert; die neue native Aufnahmefunktion muss auf macOS praktisch abgenommen werden.

## Experiment: gemeinsame GPU-Vorschau (0.12.1)
- Laufzeitbasis ist 0.11.0; die Änderungen der 0.12.0 an gemeinsamen Layout-Snapshots und der Überwachung wurden für diesen isolierten Test zurückgenommen.
- Bei laufender CaptureIQ-Ausgabe und sichtbarer Vorschau kann die vorhandene SDR-Rendertextur derselben Hochformat-Komposition einmalig verkleinert werden. Identität und OBS-Tick müssen passen; bei inkompatiblen Formaten oder fehlendem Ausgabetakt wird weiterhin direkt gerendert. Keine Änderung an Ausgabequalität, Encoder, Audio oder Puffer.
- Die Vorschau protokolliert die Zahl der wiederverwendeten und direkt gerenderten Frames. Es bleibt ein begrenzter GPU/CPU-Readback für Qt erforderlich; bei pausierter Vorschau erfolgt kein Readback. Keine behauptete Performance-Einsparung ohne Laufzeitmessung.
- A/B-Test mit 0.11.0: gleicher OBS-Neustart, Spielszene, Encoderanzahl, konfigurierte Puffer und Qualität, jeweils Vorschau sichtbar und pausiert messen. Prüfen: Vorschaufarbe, Anordnung, FPS, Dock-Wechsel sowie Replay-Dateien (Spuren, Auflösung, FPS, Integrität). Bei Verschlechterung nicht veröffentlichen. Die Optimierung allein erklärt oder behebt keine Kodierungsspitzen bei pausierter Vorschau.

## Export-Ziel und Echtzeit-Analyse

Unter Einstellungen → Export wird der gemeinsame Zielordner für künftige fertige Reels und XML-Dateien unabhängig von Szenensammlungen gespeichert. OBS-Aufnahmen und Replay-Dateien bleiben unverändert im OBS-Aufnahmeordner. Der Exportordner wird beim Start nicht abgefragt (auch wenn ein externes Laufwerk getrennt ist). Standardziel: `Movies/CaptureIQ Exports` im Benutzerverzeichnis. Im gleichen Reiter werden fertiges Video und XML-Timeline unabhängig gewählt (mindestens ein Format), das Schnittprogramm (DaVinci Resolve, Premiere Pro, Final Cut Pro) und der zusätzliche XML-Vor-/Nachlauf (0–300 s, Standard je 5 s) gespeichert. XML-Einstellungen sind bei reinem Videoexport deaktiviert, bleiben aber erhalten. Die Zeitreserven gelten nur für die spätere XML-Timeline und werden auf vorhandenes Material begrenzt. Die Einstellungen sind vorbereitet; tatsächliche Ausgabe der Videos und kompatible XML-Dateien folgen mit der KI- und Exportpipeline.

Für die KI ist zuerst eine Echtzeit-Analyse geplant: bereits gerenderte Bilder niedrig aufgelöst und in begrenzter Abtastrate an einen unabhängigen Worker übergeben, ohne den OBS-Renderthread zu blockieren oder einen weiteren Videoencoder zu starten. Bei Rückstau nur Analyse-Samples auslassen, niemals Aufnahme- oder Streamframes. Finale Videos und XML nach Erkennung aus gespeichertem Material erstellen. Erst nach vergleichbaren Belastungstests entscheiden, ob die nachgelagerte Analyse benötigt wird.

## KI-Test: lokale Warzone-HUD-Erkennung (0.13.0)
Unter Einstellungen → KI-Test lässt sich ein nur für diese OBS-Sitzung aktiver Test einschalten. Er nutzt vorhandene 540 × 960 Shorts-Vorschaubilder ohne neuen GPU-Readback oder Encoder; bei pausierter/verdeckter Vorschau wartet er. Ein Worker nimmt maximal zwei Samples pro Sekunde an, ohne Warteschlange bei Überlastung. Apple Vision erkennt englische/deutsche HUD-Texte lokal; feste Wortregeln und Entprellung markieren Eliminierungs- und Team-Wipe-Kandidaten. Das Dock zeigt Samplezahl, Kandidaten, OCR-Dauer, Fehler und übersprungene Samples; OBS-Log enthält Kandidaten mit Framezeit. Nach drei aufeinanderfolgenden Fehlern wird der Test beendet. Keine Audioanalyse, keine Speicherung von OCR-Rohtext, keine fertigen Clips, kein XML; Textsignale müssen im sichtbaren Hochformat enthalten sein. Kandidaten können falsch erkannt werden, insbesondere in Menüs; Test mit tatsächlichem Gameplay erforderlich. Für einen A/B-Test dieselbe OBS-Konfiguration mit und ohne KI-Test 30 Minuten messen. Die Ergebnisse dienen zur Entscheidung über den nächsten Analysepfad.

## KI-Test: unabhängige Gameplay-Quelle (0.13.1)
Im KI-Test ist alternativ zur bisherigen Shorts-Vorschau eine vorhandene Videoquelle wählbar. Bei aktivem Gameplay kann links, rechts, mittig oder das ganze Bild erfasst werden (1 Bild/s standardmäßig, optional 2). Die bereits aktive OBS-Quelle wird punktuell in eine begrenzte Textur gerendert (maximal 518400 Pixel) und nach zwei OBS-Ticks gelesen; keine aktive OCR-Queue, kein zweiter Encoder, keine neue Capture-Instanz. Die zusätzliche Renderarbeit ist zu messen. Nicht aktive Quellen werden nicht aktiviert. Optionale Spielernamen werden in seitlichen Bereichen am Anfang einer OCR-Zeile gesucht; Wiederholungen werden zwölf Sekunden seit letztem Auftreten unterdrückt. Feed-Kandidaten und HUD-Kandidaten sind bewusst getrennte Zähler und können falsch positiv sein, z. B. in Menüs; keine bestätigten Kill-Zahlen. Namen werden nur im Sitzungsspeicher verarbeitet, nicht in Logs geschrieben. Keine automatische Speicherung oder Schnittentscheidung. Test: getrennte Vergleichsläufe Shorts vs. Game-Quelle links/rechts/ganze Aufnahme bei 1 Bild/s, jeweils mit unveränderter Aufnahmequalität. Bei GPU- oder OCR-Fehlern wird der Test beendet.

## Entwicklung
- [Native Bedienung und Abnahme](native/README.md)
- [Architektur](docs/ARCHITEKTUR.md)
- GitHub-Actions-Workflow **Native macOS dock (experimental)** für Test-Builds: bei Änderungen an der Version auf main oder manuell.

## SDK-unabhängige Tests
```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Der Metadatenkern prüft Pufferabdeckung ohne echte Medien, die Quellenauswahl nutzt stabile UUIDs, die Geometrietests prüfen Position, Zuschnitt und Skalierung. Der nächste Meilenstein nach der visuellen Abnahme ist die Laufzeitvalidierung der gekoppelten Medienausgaben. Noch kein Code aus Nightcut oder Source Record integriert.

macOS-Installation per `.pkg` aus GitHub Releases. Noch nicht notarisiert. Siehe native/README.md.

## Update-Hinweis
Der Dock zeigt nur bei einem neueren veröffentlichten Build „Update verfügbar, jetzt aktualisieren“ an. Der PKG-Download öffnet sich direkt im Browser; bei einem öffentlichen Repository ist keine GitHub-Anmeldung erforderlich. OBS vor der Installation vollständig beenden. Die unabhängige Vorschau nutzt eine begrenzte 540 × 960 GPU-Textur (OBS-Bildrate, max. 60 Bilder/s) mit zwei wechselnden Staging-Puffern und wird ereignisgesteuert als Qt-Bild dargestellt, damit kein separates natives Fenster über andere Docks geraten kann. Die Zielauflösung gilt auch für den gekoppelten Hochformat-Encoder. Die Vorschau wird beim Wechsel auf einen anderen Dock-Tab ausgesetzt und beim Zurückwechseln nur dann fortgesetzt, wenn sie vorher aktiv war.

Die Versionsprüfung nutzt die GitHub-Releases-API dieses Repositorys. Sie berücksichtigt veröffentlichte Test-Builds mit passendem macOS-arm64-Installer und benötigt weder ein getrenntes Versionsrepository noch einen Zugriffstoken.

Die Update-Abfrage verwendet im Hintergrund libcurl mit regulärer TLS-Zertifikatsprüfung (kein Qt-TLS-Plugin erforderlich). Fehler werden im OBS-Log protokolliert. Die manuelle Updateprüfung befindet sich im Zahnrad-Einstellungsdialog und zeigt Suche, aktueller Stand, neues Update oder Fehler an. Der Plugin-Manager erhält Name und Versionsnummer aus dem mitinstallierten Manifest; `src/version.txt` ist die gemeinsame Quelle für Build, PKG und Manifest.

## Gekoppelte Aufnahme und Replay
OBS bleibt die einzige Aufnahme- und Replay-Steuerung. CaptureIQ übernimmt den aktiven Encoder samt Einstellungen, OBS-Videotakt, Audio-Mix-Spuren und Replay-Grenzen. Normale OBS-Aufnahmen und Replays bleiben unverändert; Hochformat-Dateien werden in `CaptureIQ Shorts` unter dem jeweiligen Aufnahmeverzeichnis angelegt. Unterstützt sind Standard-Ausgaben (FFmpeg-Muxer, Hybrid-MP4/MOV) und der native OBS-Replay-Puffer. Ein benutzerdefinierter FFmpeg-Ausgang wird nicht gekoppelt. Die Auflösung kann während aktiver Ausgaben nicht gewechselt werden. Der Replay-Speicherimpuls folgt dem tatsächlichen OBS-Speichersignal; die Endzeitpunkte können geringfügig abweichen. Ressourcenbedarf und tatsächliche Ausgabe-FPS müssen im Test geprüft werden.

## Layout-Tabs
Shorts und Live sind unabhängige 9:16-Layouts. Beide nutzen dieselben verfügbaren OBS-Quellen, speichern Auswahl, Reihenfolge, Sichtbarkeit, Sperre, Transformation und Auflösung aber getrennt pro Szenensammlung. + öffnet eine Mehrfachauswahl. Listenreihenfolge: oben = Vordergrund; Drag-and-drop verändert nur das aktive Layout. Auge und Schloss steuern die jeweilige Videoquelle. Rein audiofähige Quellen sind informativ, die Audiospuren der Aufnahme bleiben global. Die bisherige Shorts-Speicherreihenfolge wird kompatibel beibehalten; Wechsel auf Live verändert keine laufende Shorts-Aufnahme. Live kann über den Kamera-Button neben + die vorhandene OBS-Kameraerweiterung auf macOS mit der eigenständigen Live-Leinwand versorgen.

0.9.1: Quellenschaltflächen verwenden OBS-eigene Toolbar, Icon-Ressourcen und Theme-Klassen (`icon-plus`, `indicator-visibility`, `indicator-lock`). Keine feste Breite für den Plus-Button; Bedienung und Layoutspeicherung bleiben unverändert. Sichtprüfung mit Standard-/Hell-/Dunkel-Theme auf macOS erforderlich.


### 0.10.0 — Live-Kamera (macOS, Laufzeittest ausstehend)
- Kamera-Button neben + startet/stoppt ausschließlich die Live-Leinwand, auch wenn Shorts aktiv oder das Dock verborgen ist. Aufnahme und Replay bleiben gekoppelt an OBS, inklusive der tatsächlich aktiven Audioencoder und Audiomischungen.
- Nutzt die bereits installierte OBS-Kameraerweiterung. Vor dem Start andere virtuelle Kameras (auch Aitum) beenden. Im Zielprogramm „OBS Virtual Camera“ auswählen. Kein eigener Kameratreiber, kein Audio über die Kamera. Formatannahme und Bildrate durch Zielprogramme sind separat zu testen.
- Test: 1080 × 1920 Live, 1440 × 2560 Shorts; Live-Kamera starten, Tab wechseln, Vorschau pausieren, gleichzeitig global aufnehmen/Replay speichern, Kamera stoppen. Im Empfänger muss das unabhängige Live-Bild ohne Verzerrung erscheinen; Shorts-Dateien müssen unverändert bleiben. Aitum bis zum erfolgreichen Test behalten.
- Export-Voreinstellungen und tatsächliche XML-Timeline-Ausgabe für Resolve/Premiere sind ein separater nächster Schritt; noch nicht verfügbar.

#### Gemeinsame Video-Einstellungen
Das Auflösungs-Dropdown im Dock entfällt. Über das Zahnrad lassen sich Shorts/Aufnahme und Live/Kamera getrennt konfigurieren: „Globale OBS-Einstellungen übernehmen“ oder eigene 9:16-Auflösung und FPS. Die globalen Audioencoder, Spuren und Aufnahmeparameter bleiben unverändert. Neue Szenensammlungen übernehmen beide globalen Einstellungen; zuvor gespeicherte manuelle Breiten bleiben bestehen. Die OBS-Hauptgrafikschleife bestimmt den Takt aller Leinwände: nur exakte ganzzahlige FPS-Teiler (z. B. 60 → 30) sind ohne künstliche Frames möglich. Shorts benutzt den Encoder-FPS-Divisor; Live übergibt nur jedes n-te Frame mit passender Sample-Dauer. Die tatsächliche FPS-Annahme durch die macOS-Kameraerweiterung und Empfänger muss separat getestet werden. Einstellungen werden pro Szenensammlung gespeichert; laufende Ausgaben lassen sich nicht umkonfigurieren. XML-Exporte sind weiterhin ein separater Folgeschritt.

### 0.11.0 — Unabhängige Aufnahmesteuerung
Aufnahme und Replay haben je einen persistenten Modus: Automatisch (folgt OBS), Manuell (eigene Start-/Stopp-/Speichersteuerung nur im Shorts-Tab), Deaktiviert. Manuelle Ausgabe startet keinen globalen OBS-Output, liest das aktive erweiterte OBS-Aufnahmeprofil und verwendet dessen separaten Aufnahmeencoder, Standard-Dateiformat, Audiomischungen und Bitraten. Im einfachen Modus, bei benutzerdefiniertem FFmpeg oder gemeinsamem Stream-Encoder wird ein klarer Hinweis ausgegeben; die bisherige automatische Kopplung bleibt verfügbar. Dateien liegen weiterhin im Unterordner CaptureIQ Shorts. Beim Profil-/Szenensammlungswechsel stoppen die Ausgaben. Die Modi sind während laufender Shorts-Ausgaben nicht umstellbar.

### Geplante Export-Pipeline
Drei Modi: fertiges Reel ohne zusätzliche Projektdatei, Schnittprojekt (XML + referenzierte Medien), oder beides. Zielprogramme DaVinci Resolve, Premiere Pro und Final Cut Pro mit geeigneten XML-Dialekten. Individueller Vor-/Nachlauf nur in der XML-Timeline: 30 Sekunden Reel + je 5 Sekunden verfügbare Aufnahme = 40 Sekunden Timeline; Marker kennzeichnen den eigentlichen KI-Schnitt. Keine Löschung globaler OBS-Medien; temporäres CaptureIQ-Rohmaterial nur nach erfolgreichem finalem Render und wenn nicht von XML benötigt. Analyse, Render und XML-Export sind noch nicht implementiert.

Die Vorschau-Kopfzeile zeigt die Auflösung und FPS in einer kompakten, einzeiligen Anzeige. Ein themenspezifischer Play/Pause-Button steuert die Vorschau. Bei sehr schmalem Dock ist die vollständige Information als Tooltip verfügbar.

## KI-Test: gezielter Multiplayer-Killfeed (0.13.2)
Ein kleines Fenster links (42 % Breite, 40–66 % Bildhöhe) ist auf realen CoD-Hardcore-Multiplayer-Bildern kalibriert. Die Erkennung verarbeitet OCR-Boxen mit ihren Koordinaten, toleriert einzelne Namensfehler, sucht den Verursacher links und ein Opfer auf derselben Zeile rechts, unterdrückt Wiederholungen für vier Sekunden seit letzter Sichtung und lässt den Shorts-Vergleich weiterhin zu. Der Ausschnitt nutzt denselben begrenzten GPU-Sampler. Die Regeln sind heuristisch, nicht als Waffen-/Kill-Identifikation verifiziert. Warzone-/DMZ-spezifische Profile, Audioanalyse und Multikill-Gruppierung folgen separat; die generischen Bereiche bleiben wählbar.

## Content-Ordner (0.13.3)
Der Ordner-Button im Dock öffnet den aktuell eingestellten Exportordner im Finder. Über das kleine Auswahlmenü lässt sich alternativ der CaptureIQ-Shorts-Unterordner des OBS-Aufnahmeverzeichnisses öffnen. Ein nicht erreichbarer Ordner wird gemeldet; nur der noch nicht angelegte Standard-Exportordner kann beim Öffnen erzeugt werden. Der Button startet keine Aufnahme und keine Analyse.

## Experimenteller Reel-Export (0.13.5)
Unter Exportieren kann die automatische Highlight-Sicherung aktiviert werden. Bei aktivem KI-Test und CaptureIQ-Replay werden Kandidaten nach acht Sekunden Nachlauf (bei fortlaufenden Kandidaten in Gruppen) selbstständig gesichert, ohne den globalen OBS-Speichervorgang anzustoßen. Nur der private Replaypuffer wird im Auto-Modus auf 90 Sekunden begrenzt; die globale OBS-Konfiguration bleibt unverändert. Zwischenstände sind private Replay-Rohdateien. Bis zu 512 Exportaufträge werden in einer atomar gespeicherten lokalen JSON-Warteschlange vorgemerkt. FFmpeg startet erst ohne aktive OBS-Ausgaben; bei erneuter Ausgabe wird der Auftrag pausiert. Die Originalqualität bleibt Ziel, die konkrete Ausgabe muss in OBS verifiziert werden. XML wird noch nicht erzeugt und bei gewähltem XML bleibt die Rohdatei erhalten. Bei einem Fehler bleiben Rohdateien erhalten. Ein Kandidat unmittelbar vor dem Pufferstopp kann seinen Nachlauf noch nicht erreicht haben. Lokales ffmpeg/ffprobe erforderlich.
