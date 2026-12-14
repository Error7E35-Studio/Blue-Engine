# Blue Engine · Deutsch

Blue Engine wird von Error7E35 Studio entwickelt und ist ein experimentelles Modernisierungsprojekt auf Basis der Source Engine: **Die Schnittstellensemantik bestehender Source-Spiel-DLLs (`client.dll` / `server.dll`) bleibt unverändert, während Engine, Renderer, Physik und Laufzeit darunter ersetzt werden.**

**Architekturgrenze** — `betest.exe` → `launcher.dll` → `Engine.dll`; `Bridge.dll` übersetzt Source-SDK-Schnittstellen in native Blue-APIs, sodass die Spiel-DLLs weitgehend unverändert laufen.
**Engine-Ebene** — eigene ECS-Laufzeit und tier0, bgfx-Rendering (DX11 / DX12 / OpenGL / Vulkan), Jolt-Physik (über VPhysics-Jolt), NUMA-bewusste Job-Laufzeit.
**Status** — derzeit Developer Beta 3 (in Entwicklung), nur für Entwicklung und Tests. Das Repository enthält keine Spielressourcen oder vorgebauten Spielinhalte; für den Build werden eigene Source SDK Base 2013 Multiplayer-Laufzeitdateien und Half-Life-2-Ressourcen benötigt.

**Developer Beta 3 · 32300**

## Lokale Einrichtung unter Windows x64

Verwende Steam-Installationen von Source SDK Base 2013 Multiplayer (App-ID `243750`) und Half-Life 2, zu deren Nutzung du berechtigt bist. SDK-Version und Architektur müssen zum verwendeten Blue-Engine-Build passen.

1. Öffne die lokale Installation von Source SDK Base 2013 Multiplayer. Kopiere die benötigten Laufzeitdateien aus `bin` nach `Windows\bin` von Blue Engine. Behalte die Verzeichnisstruktur bei und überspringe vorhandene Dateien, damit die Blue-Engine-Module erhalten bleiben. Prüfe bei `bin\x64` die DLL-Suchpfade des Launchers und halte x86- und x64-DLLs getrennt.
2. Kopiere den gesamten Ordner `platform` aus dem Hauptverzeichnis derselben SDK-Installation nach `Windows\platform` in Blue Engine. Er liegt neben `Windows\bin`. Behalte seine Unterordnerstruktur bei.
3. Kopiere die benötigten Spielressourcen aus `hl2` der Half-Life-2-Installation nach `Windows\betest\custom\hl2\`. Jede `*_dir.vpk` gehört zusammen mit allen zugehörigen Datenteilen in denselben Ordner. Behalte bei einzelnen Dateien die Struktur von `materials`, `models`, `sound` und `maps` bei. Karten anderer Spiele stammen aus deren eigenen Installationen.
4. Starte Steam und führe `betest.exe` aus dem Ordner `Windows` aus. Prüfe bei fehlenden DLLs deren Architektur und Suchpfad. Zusätzliche Abhängigkeiten wie OpenAL beziehst du aus einem unterstützten Build oder einer offiziellen Distribution.

Aus Steam kopierte Dateien dienen der lokalen Einrichtung. Verwende zur Weitergabe von Blue Engine ein Paket ohne diese Kopien. Der Start nach dem Zusammenstellen wurde noch nicht geprüft.

## Aus dem Quellcode bauen

Öffne unter Windows `everything.sln` in Visual Studio 2022 und wähle `Release | x64`. BPC ist der eigenständige Qt-Projektgenerator. Die CMake-Presets für Apple Silicon decken den portablen Kern ab. Hinweise zur grafischen Laufzeit stehen in der Haupt-README.

## Lizenzierung

Der eigene Code von Blue Engine ist unter Bedingungen verfügbar, die die kommerzielle Nutzung einschränken. Das Source SDK, die von Valve abgedeckten Teile von Bridge und weitere Drittkomponenten behalten ihre jeweiligen Lizenzbedingungen. Maßgeblich sind die Originaltexte.

[Haupt-README](../../README.md) · [BPC-Dokumentation](../../tools/bpc/README.md) · [Projektlizenz](../../LICENSE.txt) · [Lizenzumfang](../../LICENSING.md) · [Drittanbieterhinweise](../../THIRD_PARTY_NOTICES.md)
