# CaptureIQ — Entwicklungsstand 0.2-dev (privater Arbeitsname)

Dieses Paket ist **kein installierbares OBS-Plugin**. Es enthält die erste plattformneutrale Logik der Recording Engine und den Architekturentwurf. Es wurde unter Linux mit GCC und C++17 getestet; OBS, macOS und Windows wurden nicht getestet. Noch kein Code aus Nightcut oder Source Record integriert.

## Test ohne externe Bibliotheken
```sh
c++ -std=c++17 -Wall -Wextra -Werror -pedantic tests/replay_test.cpp -o replay_test
./replay_test
```
Alternativ mit CMake 3.20+:
```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Der Test prüft fehlende Quellen, Lücken, zusammenhängende Intervalle, Namensänderungen, Pufferablauf und ungültige Einträge. Zeiten im Kern sind Nanosekunden relativ zum Sitzungsbeginn; Testwerte sind bewusst klein. Der Kern verwaltet weder Mediendateien noch Encoderdaten und ist momentan für Aufrufe über einen einzelnen Kontrollthread gedacht. Er ist eine Vorstufe, keine Synchronisationsgarantie.

## Nächster Meilenstein
OBS SDK und unterstützte OBS-Versionen bestimmen und den nativen Adapter bauen: Quellen identifizieren, sichere Aufnahme-/Stopp-Ereignisse verbinden, Medienzeitstempel abbilden und echte Aufnahmen überprüfen. Der Source-Record-Adapter ist ein Übergang für die erste Integration, keine dauerhafte Nutzerabhängigkeit.

Siehe docs/ARCHITEKTUR.md.

## 0.2-dev: Quellen-Dock
Der Stand enthält zusätzlich einen nativen OBS/Qt-Adapter als unkompilierten Quellcode, eine separat getestete UUID-basierte Auswahl und ein optionales CMake-Buildziel. Siehe native/README.md. Kein installierbares macOS-/Windows-Binary; keine echte Aufnahme aktiv. 

## Automatisierte Tests
Der Workflow **Core tests** soll manuell in GitHub Actions auf macOS und Windows ausgeführt werden. Er baut bewusst nur den SDK-unabhängigen Kern, kein OBS-Plugin. Keine automatischen kostenrelevanten Build-Jobs bei Push. Vor einem nativen Build muss die passende OBS/Qt-SDK-Version festgelegt werden.
