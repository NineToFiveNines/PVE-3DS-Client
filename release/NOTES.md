# PocketVE 0.10.0

**Stable release, tested on Old 3DS XL.**

PocketVE is a Proxmox VE and Proxmox Backup Server client for the Nintendo 3DS family.

## What's new in 0.10.0

- Security: a stored token secret is now bound to its server (host, port, token id, key). Re-enter your API tokens once after updating (the server list shows "Token needed" for each). A QR code that carries another key for a server you already stored (whatever its token id) must go through the two "Fingerprint changed" confirmations. JSON nested deeper than 64 levels is refused.
- Readable everywhere: every text is drawn at a fixed size with a font made for that size (titles 20 px, body 16 px, nothing smaller than 14 px), in SemiBold / Bold, with at least 7:1 contrast. Fewer things per screen: details moved to the top screen, lists keep at most 4 columns, the hint bar shows at most 3 hints.
- Settings > Display: text size Normal / Large, scrolling speed of long labels (Slow / Medium / Fast), high contrast. Settings > Controls: the Circle Pad works like the D-pad or scrolls lists on its own.
- Same buttons everywhere: A selects or edits, B goes back when released (held one second: server list, without going back first), START opens the menu of the current object (power actions, server and node menus, also on a broken server list), X is the screen's other action, Y only searches or filters (the histories switch with left / right), R refreshes, L changes tab, SELECT shows the controls. The house icon (top left of the touch screen) goes back to the server list. To quit: HOME then Close, or START on the server list > Quit PocketVE (asks once).
- Edit a guest's configuration: name, cores, sockets, memory, minimum memory, OS type, start at boot, start order, notes and tags, with checks, a review of the changes before sending, and a "Reboot needed" notice for changes that wait for a restart.
- Guest hardware: add a disk (bus, storage, size), grow a disk (never shrink; refused when its size is unknown; the resize task is followed and a failure shown), detach a disk, delete an unused volume or remove a network interface (two red confirmations and the guest's ID typed), add or edit a network interface (bridge, model, VLAN tag, firewall; the MAC and every other option are kept, an interface with too many options is not edited). The chosen device is checked again right before sending: if the configuration changed meanwhile, nothing is sent.
- Configuration editing is safe: Cancel on the keyboard keeps the field unchanged; notes keep their line breaks (too long ones are locked, not cut); unsent changes are kept per guest across Back, Home and other guests; a field changed on the server meanwhile is marked and must be resolved (keep mine / take the server's) before sending; nothing is sent without the configuration digest; discarding asks first; memory below the minimum memory is refused.
- Text really has its size on the console: citro2d scales every text by 30 / cell height of its font, which is now compensated. Titles are 20 px (they ended near 15 px), body text is exactly as wide as measured (no more overflowing boxes), the PocketVE name of the top bar is readable (it was 6 px).
- Console screen: keyboard labels, status line, session menu and controls are 14 px at least (they were 6 to 8 px); Home / End / PgUp / PgDn keys show symbols; the controls take three pages; a dim veil sits under the menus.
- Fixes found by drawing every screen in every language on the PC: titles no longer under the house icon (Settings, controls), the top bar's "SELECT Help" never covers the name, a status line cut inside a Russian letter, the dashboard filter arrows (missing from the fonts), red warnings and buttons with too little contrast, values squeezed in gauges ("87 / 96 GiB"), "No recent verify" and offline states squeezed in narrow columns, the first-server text running into its buttons.
- Snapshots: A on a snapshot offers Restore, Delete or Information; X takes a new one.
- Readable status bar: battery, Wi-Fi and clock are bigger; "SELECT Help" is always shown; old data shows its age in amber.

## Installation

- `PocketVE-0.10.0.cia`: install it with a title manager on the console (for example FBI). PocketVE then appears on the HOME Menu.
- `PocketVE-0.10.0.3dsx`: copy it to the `/3ds/` folder of the SD card and start it from the Homebrew Launcher.
- Server side: PocketVE connects with a Proxmox API token. `tools/pocketve-setup.sh`, run as root on the Proxmox VE or Proxmox Backup Server node, creates a dedicated user and token and shows a QR code to scan in PocketVE (Add server > Scan QR code). `--readonly` gives a read-only token.

## Checksums (SHA-256)

```
e0ffdd8c1f028a7d0d713989489a61c7cd86c6ea1538736d9630d4567088576c  PocketVE-0.10.0.3dsx
9625d77bae8e76758c6fcd65b55c8277ecc3ecc240b247e79d6cc85daac1e604  PocketVE-0.10.0.cia
```

MIT licence, Copyright (c) 2026 NineToFiveNines. Third-party components and their licences: `THIRD_PARTY_NOTICES.md`.

---

# PocketVE 0.10.0 (français)

**Version stable, testée sur Old 3DS XL.**

PocketVE est un client Proxmox VE et Proxmox Backup Server pour la famille Nintendo 3DS.

## Nouveautés de la 0.10.0

- Sécurité : le secret d'un jeton enregistré est désormais lié à son serveur (hôte, port, identifiant du jeton, clé). Saisissez de nouveau vos jetons d'API une fois après la mise à jour (la liste des serveurs affiche « Jeton requis » pour chacun). Un code QR qui porte une autre clé pour un serveur déjà enregistré (quel que soit l'identifiant de son jeton) passe par les deux confirmations « Empreinte modifiée ». Un JSON imbriqué sur plus de 64 niveaux est refusé.
- Lisible partout : chaque texte est dessiné à une taille fixe avec une police faite pour cette taille (titres 20 px, corps 16 px, rien en dessous de 14 px), en SemiBold / Bold, avec un contraste d'au moins 7:1. Moins d'éléments par écran : les détails passent sur l'écran du haut, les listes gardent au plus 4 colonnes, la barre d'aide affiche au plus 3 indications.
- Paramètres > Affichage : taille du texte Normale / Grande, vitesse du texte défilant pour les libellés longs (Lent / Moyen / Rapide), contraste élevé. Paramètres > Commandes : le pad circulaire fonctionne comme la croix ou fait défiler les listes à lui seul.
- Mêmes boutons partout : A sélectionne ou modifie, B revient en arrière au relâchement (maintenu une seconde : liste des serveurs, sans revenir en arrière d'abord), START ouvre le menu de l'objet affiché (actions d'alimentation, menus du serveur et du nœud, y compris sur une liste de serveurs endommagée), X est l'autre action de l'écran, Y sert uniquement à chercher ou filtrer (les historiques changent avec gauche / droite), R actualise, L change d'onglet, SELECT affiche les commandes. L'icône maison (en haut à gauche de l'écran tactile) ramène à la liste des serveurs. Pour quitter : HOME puis Fermer, ou START sur la liste des serveurs > Quitter PocketVE (une seule confirmation).
- Modifier la configuration d'un invité : nom, cœurs, sockets, mémoire, mémoire minimale, type d'OS, démarrage au boot, ordre de démarrage, notes et étiquettes, avec contrôles, récapitulatif des changements avant l'envoi et mention « Redémarrage requis » pour les changements qui attendent un redémarrage.
- Matériel de l'invité : ajouter un disque (bus, stockage, taille), agrandir un disque (jamais réduire ; refusé quand sa taille est inconnue ; la tâche de redimensionnement est suivie et un échec est affiché), détacher un disque, supprimer un volume inutilisé ou retirer une interface réseau (deux confirmations rouges et l'ID de l'invité à saisir), ajouter ou modifier une interface réseau (pont, modèle, VLAN, pare-feu ; l'adresse MAC et toutes les autres options sont conservées, une interface avec trop d'options n'est pas modifiée). Le périphérique choisi est vérifié de nouveau juste avant l'envoi : si la configuration a changé entre-temps, rien n'est envoyé.
- Modification de configuration sûre : Annuler sur le clavier laisse le champ inchangé ; les notes gardent leurs retours à la ligne (les notes trop longues sont verrouillées, jamais coupées) ; les changements non envoyés sont conservés par invité à travers Retour, l'accueil et les autres invités ; un champ modifié entre-temps sur le serveur est signalé et doit être résolu (« Garder ma valeur » / « Prendre celle du serveur ») avant l'envoi ; rien n'est envoyé sans l'empreinte (digest) de la configuration ; abandonner les changements demande d'abord confirmation ; une mémoire inférieure à la mémoire minimale est refusée.
- Le texte a vraiment sa taille sur la console : citro2d met chaque texte à l'échelle 30 / hauteur de cellule de sa police, ce qui est désormais compensé. Les titres font 20 px (ils finissaient vers 15 px), le corps du texte est exactement aussi large que mesuré (plus de boîtes qui débordent), le nom PocketVE de la barre du haut est lisible (il faisait 6 px).
- Écran console : libellés du clavier, ligne d'état, menu de session et commandes font au moins 14 px (ils faisaient 6 à 8 px) ; les touches Home / End / PgUp / PgDn affichent des symboles ; les commandes tiennent sur trois pages ; un voile sombre passe sous les menus.
- Corrections trouvées en dessinant chaque écran dans chaque langue sur PC : titres qui ne passent plus sous l'icône maison (Paramètres, commandes), « SELECT Aide » de la barre du haut qui ne recouvre plus jamais le nom, une ligne d'état coupée au milieu d'une lettre russe, les flèches du filtre du tableau de bord (absentes des polices), avertissements et boutons rouges au contraste insuffisant, valeurs tassées dans les jauges (« 87 / 96 GiB »), « No recent verify » et états hors ligne tassés dans des colonnes étroites, texte du premier serveur qui débordait sur ses boutons.
- Instantanés : A sur un instantané propose Restaurer, Supprimer ou Informations ; X en prend un nouveau.
- Barre d'état lisible : batterie, Wi-Fi et horloge plus grands ; « SELECT Aide » toujours affiché ; les données anciennes indiquent leur âge en ambre.

## Installation

- `PocketVE-0.10.0.cia` : installez-le avec un gestionnaire de titres sur la console (par exemple FBI). PocketVE apparaît ensuite dans le menu HOME.
- `PocketVE-0.10.0.3dsx` : copiez-le dans le dossier `/3ds/` de la carte SD et lancez-le depuis le Homebrew Launcher.
- Côté serveur : PocketVE se connecte avec un jeton d'API Proxmox. `tools/pocketve-setup.sh`, lancé en root sur le nœud Proxmox VE ou Proxmox Backup Server, crée un utilisateur et un jeton dédiés et affiche un code QR à scanner dans PocketVE (Ajouter un serveur > Scanner un QR code). `--readonly` donne un jeton en lecture seule.

## Sommes de contrôle (SHA-256)

```
e0ffdd8c1f028a7d0d713989489a61c7cd86c6ea1538736d9630d4567088576c  PocketVE-0.10.0.3dsx
9625d77bae8e76758c6fcd65b55c8277ecc3ecc240b247e79d6cc85daac1e604  PocketVE-0.10.0.cia
```

Licence MIT, Copyright (c) 2026 NineToFiveNines. Composants tiers et leurs licences : `THIRD_PARTY_NOTICES.md`.
