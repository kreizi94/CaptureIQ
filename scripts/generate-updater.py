from pathlib import Path
import sys
root = Path(__file__).resolve().parent
shell = (root / "install-dev.sh").read_text()
# AppleScript permits multiline quoted text and backslash escaping.
literal = '"' + shell.replace("\\", "\\\\").replace('"', '\\"') + '"'
script = '''-- CaptureIQ private developer updater; run in Script Editor or from CaptureIQ.
on run
    try
        set zipFile to choose file with prompt "CaptureIQ: Lade die ZIP aus deinem eigenen GitHub-Actions-Build herunter und wähle sie aus."
        set shaDialog to display dialog "Füge die SHA-256-Prüfsumme genau dieser ZIP aus dem vertrauenswürdigen GitHub-Build ein. Äußeres Actions-Archiv und innere Plugin-ZIP haben unterschiedliche Prüfsummen." default answer "" buttons {"Abbrechen", "Weiter"} default button "Weiter" cancel button "Abbrechen" with title "CaptureIQ Update"
        set digest to text returned of shaDialog
        set trustDialog to display dialog "Unsere privaten Testbuilds sind nur ad hoc signiert und nicht Apple-notarisiert. Standard behält den macOS-Downloads-Schutz bei. Nur wenn du diesen eigenen, überprüften Build ausdrücklich vertraust, kannst du die Quarantäne ausschließlich für dieses Plugin entfernen. Das ist keine Apple-Sicherheitsprüfung." buttons {"Abbrechen", "Standard", "Testbuild freigeben"} default button "Standard" cancel button "Abbrechen" with title "CaptureIQ – Installationsmodus" with icon caution
        set modeName to "standard"
        if button returned of trustDialog is "Testbuild freigeben" then set modeName to "trusted-dev"
        display dialog "Beende OBS vollständig (keine aktive Aufnahme, kein Stream). Klick auf Installieren, der Helfer wartet bis zu zwei Minuten auf das normale Beenden. OBS nicht wieder starten, bis die Erfolgsmeldung erscheint." buttons {"Abbrechen", "Installieren"} default button "Installieren" cancel button "Abbrechen" with title "CaptureIQ Update"
        set archivePath to POSIX path of zipFile
        set homePath to POSIX path of (path to home folder)
        set shellSource to __SCRIPT__
        with timeout of 180 seconds
            set resultText to do shell script ("/bin/bash -c " & quoted form of shellSource & " -- " & quoted form of archivePath & " " & quoted form of digest & " " & quoted form of modeName & " " & quoted form of homePath)
        end timeout
        display dialog (resultText & return & return & "Du kannst OBS jetzt normal starten.") buttons {"OK"} default button "OK" with title "CaptureIQ Update"
    on error errText number errNumber
        if errNumber is not -128 then display dialog errText buttons {"OK"} default button "OK" with icon stop with title "CaptureIQ Update fehlgeschlagen"
    end try
end run
'''.replace("__SCRIPT__", literal)
out = root / "CaptureIQ-Update.applescript"
if "--check" in sys.argv:
    if not out.exists() or out.read_text() != script:
        raise SystemExit("Generated updater is stale")
else:
    out.write_text(script)
