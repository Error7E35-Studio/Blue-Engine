# Blue Engine · Français

Blue Engine est un projet de modernisation expérimental de Source Engine, développé par Error7E35 Studio : **il conserve la sémantique d'interface des DLL de jeu Source existantes (`client.dll` / `server.dll`) tout en remplaçant le moteur, le moteur de rendu, la physique et le runtime en dessous.**

**Frontière d'architecture** — `betest.exe` → `launcher.dll` → `Engine.dll` ; `Bridge.dll` traduit les interfaces du Source SDK en API natives Blue, ce qui permet aux DLL de jeu de fonctionner quasiment sans modification.
**Couche moteur** — runtime ECS et tier0 maison, rendu bgfx (DX11 / DX12 / OpenGL / Vulkan), physique Jolt (via VPhysics-Jolt), runtime de tâches compatible NUMA.
**État** — actuellement Developer Beta 3 (en développement), réservé au développement et aux tests. Le dépôt ne contient ni ressources de jeu ni contenu de jeu précompilé ; la compilation nécessite son propre runtime Source SDK Base 2013 Multiplayer et les ressources de Half-Life 2.

**Developer Beta 3 · 32300**

## Installation locale sous Windows x64

Utilisez vos installations Steam autorisées de Source SDK Base 2013 Multiplayer (App ID `243750`) et de Half-Life 2. Choisissez une version et une architecture du SDK qui correspondent à votre build de Blue Engine.

1. Ouvrez le dossier d’installation de Source SDK Base 2013 Multiplayer. Copiez les fichiers d’exécution requis de son dossier `bin` vers `Windows\bin` dans Blue Engine. Conservez l’arborescence et ignorez les fichiers déjà présents afin de préserver les modules Blue Engine. Si le SDK utilise `bin\x64`, vérifiez les chemins de recherche du lanceur et séparez les DLL x86 et x64.
2. Copiez le dossier `platform` complet depuis la racine de cette installation du SDK vers `Windows\platform` dans Blue Engine, au même niveau que `Windows\bin`. Conservez son arborescence.
3. Copiez les ressources nécessaires du dossier `hl2` de Half-Life 2 vers `Windows\betest\custom\hl2\`. Placez chaque `*_dir.vpk` avec tous ses volumes de données correspondants. Conservez les sous-dossiers tels que `materials`, `models`, `sound` et `maps`. Pour des cartes d’un autre jeu, utilisez son installation.
4. Lancez Steam, puis exécutez `betest.exe` depuis le dossier `Windows`. Si une DLL manque, vérifiez son architecture et son emplacement. Procurez-vous les dépendances supplémentaires, comme OpenAL, auprès d’une distribution officielle ou d’une version prise en charge.

Les fichiers copiés depuis Steam servent à votre installation locale. Distribuez Blue Engine depuis un paquet qui ne contient pas ces copies. Le démarrage après assemblage reste à vérifier.

## Compilation

Sous Windows, ouvrez `everything.sln` dans Visual Studio 2022 et choisissez `Release | x64`. BPC est le générateur de projets Qt autonome. Les préréglages CMake Apple Silicon couvrent le cœur portable. Le README principal détaille la prise en charge du moteur graphique.

## Licences

Le code propre à Blue Engine est disponible sous des conditions qui limitent l’usage commercial. Le Source SDK, les parties de Bridge couvertes par Valve et les autres composants tiers conservent leurs licences respectives. Les textes originaux font foi.

[README principal](../../README.md) · [Documentation BPC](../../tools/bpc/README.md) · [Licence du projet](../../LICENSE.txt) · [Champ des licences](../../LICENSING.md) · [Mentions tierces](../../THIRD_PARTY_NOTICES.md)
