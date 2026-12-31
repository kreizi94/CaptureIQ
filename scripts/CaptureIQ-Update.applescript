-- CaptureIQ private developer updater; run in Script Editor or from CaptureIQ.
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
        set shellSource to "#!/bin/bash
# CaptureIQ private development installer. Only called after explicit UI consent.
set -euo pipefail
export LC_ALL=C
die(){ printf '%s\\n' \"$*\" >&2; exit 1; }
[[ $# == 4 ]] || die \"Interner Parameterfehler.\"
archive=$1
expected=$(printf '%s' \"$2\" | /usr/bin/tr 'A-F' 'a-f')
expected=${expected#sha256:}
mode=$3
home=$4
[[ \"$expected\" =~ ^[0-9a-f]{64}$ ]] || die \"SHA-256 muss aus genau 64 Hex-Zeichen bestehen.\"
[[ \"$mode\" == standard || \"$mode\" == trusted-dev ]] || die \"Unbekannter Installationsmodus.\"
[[ -f \"$archive\" && ! -L \"$archive\" ]] || die \"Bitte eine ZIP-Datei auswählen.\"
[[ -d \"$home\" && \"$home\" == /* ]] || die \"Benutzerordner nicht gefunden.\"
base=\"$home/Library/Application Support/obs-studio\"
plugins=\"$base/plugins\"
target=\"$plugins/captureiq-dock.plugin\"
backups=\"$base/CaptureIQ-backups\"
[[ -d \"$base\" && ! -L \"$base\" && -d \"$plugins\" && ! -L \"$plugins\" ]] || die \"Der bisherige OBS-Plugin-Ordner fehlt.\"
[[ ! -L \"$target\" && ( ! -e \"$target\" || -d \"$target\" ) ]] || die \"Unerwarteter Zielpfad; nichts geändert.\"
[[ ! -L \"$backups\" ]] || die \"Unerwarteter Backup-Pfad; nichts geändert.\"
stage=$(/usr/bin/mktemp -d \"$base/.captureiq-update.XXXXXXXX\")
backup=\"\"
installed=0
locked=0
lock=\"$base/.captureiq-update.lock\"
cleanup(){
    status=$?
    if [[ \"$installed\" == 0 && -n \"$backup\" && -d \"$backup/captureiq-dock.plugin\" && ! -e \"$target\" ]]; then
        /bin/mv \"$backup/captureiq-dock.plugin\" \"$target\" || printf 'Backup liegt unter %s\\n' \"$backup\" >&2
    fi
    if [[ \"$locked\" == 1 ]]; then /bin/rmdir \"$lock\" || true; fi
    /bin/rm -rf -- \"$stage\"
    exit \"$status\"
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP
/bin/cp -p \"$archive\" \"$stage/input.zip\"
actual=$(/usr/bin/shasum -a 256 \"$stage/input.zip\" | /usr/bin/awk '{print $1}')
[[ \"$actual\" == \"$expected\" ]] || die \"Prüfsumme stimmt nicht. Bitte die SHA-256 genau der ausgewählten ZIP verwenden.\"
list=$(/usr/bin/zipinfo -1 \"$stage/input.zip\") || die \"ZIP kann nicht gelesen werden.\"
if [[ \"$list\" == CaptureIQ-macOS-arm64-dev.zip ]]; then
    /usr/bin/unzip -p \"$stage/input.zip\" CaptureIQ-macOS-arm64-dev.zip > \"$stage/payload.zip\"
else
    /bin/cp -p \"$stage/input.zip\" \"$stage/payload.zip\"
fi
list=$(/usr/bin/zipinfo -1 \"$stage/payload.zip\") || die \"Plugin-Archiv ungültig.\"
[[ -n \"$list\" ]] || die \"Leeres Archiv.\"
# Disallow paths outside the named bundle and symlink/special-file entries.
while IFS= read -r entry; do
    case \"$entry\" in
      captureiq-dock.plugin|captureiq-dock.plugin/*|__MACOSX/|__MACOSX/captureiq-dock.plugin/*|__MACOSX/._captureiq-dock.plugin) ;;
      *) die \"Unerwarteter Archiveintrag: $entry\" ;;
    esac
    case \"/$entry/\" in */../*|*/./*|*\\\\*) die \"Unsicherer Archiveintrag.\";; esac
done <<< \"$list\"
details=$(/usr/bin/zipinfo -l \"$stage/payload.zip\") || die \"ZIP-Metadaten fehlen.\"
if printf '%s\\n' \"$details\" | /usr/bin/grep -Eq '^[lbcdps][rwxstST-]{9}[[:space:]]'; then
    die \"Symlinks oder Spezialdateien im Archiv sind nicht erlaubt.\"
fi
/bin/mkdir \"$stage/unpacked\"
/usr/bin/ditto -x -k \"$stage/payload.zip\" \"$stage/unpacked\"
candidate=\"$stage/unpacked/captureiq-dock.plugin\"
binary=\"$candidate/Contents/MacOS/captureiq-dock\"
[[ -d \"$candidate\" && -f \"$binary\" && ! -L \"$binary\" && -f \"$candidate/Contents/Info.plist\" ]] || die \"CaptureIQ-Bundle fehlt.\"
[[ -z \"$(/usr/bin/find \"$candidate\" ! -type d ! -type f -print -quit)\" ]] || die \"Unerwarteter Dateityp im Bundle.\"
executable=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' \"$candidate/Contents/Info.plist\")
[[ \"$executable\" == captureiq-dock ]] || die \"Falsches Plugin.\"
/usr/bin/lipo \"$binary\" -verify_arch arm64 || die \"Keine Apple-Silicon-Version.\"
/usr/bin/codesign --verify --deep --strict \"$candidate\" || die \"Signaturprüfung fehlgeschlagen.\"
# Standard preserves quarantine. The optional, clearly disclosed dev-only exception
# is scoped to this checksum-verified bundle; it never changes global policy.
if [[ \"$mode\" == trusted-dev ]]; then
    /usr/bin/xattr -dr com.apple.quarantine \"$candidate\" 2>/dev/null || true
else
    # CLI extraction of an outer archive may not carry its xattr to the inner
    # ZIP. Explicitly propagate the original quarantine in standard mode.
    quarantine=$(/usr/bin/xattr -p com.apple.quarantine \"$archive\" 2>/dev/null || true)
    if [[ -n \"$quarantine\" ]]; then
        /usr/bin/xattr -wr com.apple.quarantine \"$quarantine\" \"$candidate\"
    fi
fi
# Do not replace loaded native code. Wait for the user to close OBS normally.
running(){ /usr/bin/pgrep -ix 'OBS|obs-studio|obs64' >/dev/null 2>&1; }
for ((i=0;i<120;i++)); do
    if ! running; then break; fi
    /bin/sleep 1
done
if running; then die \"OBS läuft noch. Bitte vollständig beenden und Installer erneut starten.\"; fi
# Atomic moves on the same filesystem; keep the previous version outside the plugin loader.
/bin/mkdir \"$lock\" || die \"Ein weiterer Update-Vorgang läuft oder ein vorheriger wurde unterbrochen.\"
locked=1
[[ ! -L \"$target\" && ( ! -e \"$target\" || -d \"$target\" ) ]] || die \"Unerwarteter Zielpfad; nichts geändert.\"
/bin/mkdir -p \"$backups\"
if [[ -d \"$target\" ]]; then
    backup=$(/usr/bin/mktemp -d \"$backups/previous.XXXXXXXX\")
    /bin/mv \"$target\" \"$backup/captureiq-dock.plugin\"
fi
if running; then die \"OBS wurde erneut gestartet. Update abgebrochen.\"; fi
/bin/mv \"$candidate\" \"$target\"
installed=1
printf 'CaptureIQ wurde installiert.\\n'
if [[ -n \"$backup\" ]]; then printf 'Vorherige Version: %s\\n' \"$backup\"; fi
"
        with timeout of 180 seconds
            set resultText to do shell script ("/bin/bash -c " & quoted form of shellSource & " -- " & quoted form of archivePath & " " & quoted form of digest & " " & quoted form of modeName & " " & quoted form of homePath)
        end timeout
        display dialog (resultText & return & return & "Du kannst OBS jetzt normal starten.") buttons {"OK"} default button "OK" with title "CaptureIQ Update"
    on error errText number errNumber
        if errNumber is not -128 then display dialog errText buttons {"OK"} default button "OK" with icon stop with title "CaptureIQ Update fehlgeschlagen"
    end try
end run
