# PocketVE 0.10.0

**Stable release, tested on Old 3DS XL.**

PocketVE is a Proxmox VE and Proxmox Backup Server client for the Nintendo 3DS family.

## Highlights

- Live dashboard of nodes, guests, storage and tasks; power actions with confirmations.
- Edit a guest's configuration and hardware (disks, network interfaces), with a review before sending; a configuration changed on the server meanwhile is never overwritten.
- Readable everywhere: fixed text sizes (nothing below 14 px), at least 7:1 contrast, Normal / Large text and high contrast settings.
- Same buttons on every screen: A select, B back, START object menu, X other action, Y search, R refresh, L tab, SELECT controls.
- API token secrets bound to their server; a changed server fingerprint needs two confirmations.
- Snapshots: restore, delete, information, take a new one.

## Installation

- `PocketVE-0.10.0.cia`: install it with a title manager on the console; PocketVE then appears on the HOME Menu.
- `PocketVE-0.10.0.3dsx`: copy it to the `/3ds/` folder of the SD card and start it from the Homebrew Launcher.
- Server side: `tools/pocketve-setup.sh`, run as root on the Proxmox node, creates a dedicated user and API token and shows a QR code to scan in PocketVE (`--readonly` for a read-only token).

## Checksums (SHA-256)

```
6f9a1f8991706a57c1b55336344a74b3d7fad19169add54693e75d822ecb72f3  PocketVE-0.10.0.3dsx
947332cdc37651e1aa78d17ed4102752c401708e891396357979833778e40833  PocketVE-0.10.0.cia
```

MIT licence, Copyright (c) 2026 NineToFiveNines. Third-party components: `THIRD_PARTY_NOTICES.md`.

---

# PocketVE 0.10.0 (français)

**Version stable, testée sur Old 3DS XL.**

PocketVE est un client Proxmox VE et Proxmox Backup Server pour la famille Nintendo 3DS.

## Points forts

- Tableau de bord en direct des nœuds, invités, stockages et tâches ; actions d'alimentation avec confirmations.
- Modification de la configuration et du matériel d'un invité (disques, interfaces réseau), avec récapitulatif avant l'envoi ; une configuration modifiée entre-temps sur le serveur n'est jamais écrasée.
- Lisible partout : tailles de texte fixes (rien sous 14 px), contraste d'au moins 7:1, réglages Texte normal / grand et contraste élevé.
- Mêmes boutons sur chaque écran : A sélectionner, B retour, START menu de l'objet, X autre action, Y recherche, R actualiser, L onglet, SELECT commandes.
- Secrets des jetons d'API liés à leur serveur ; une empreinte de serveur modifiée demande deux confirmations.
- Instantanés : restaurer, supprimer, informations, en prendre un nouveau.

## Installation

- `PocketVE-0.10.0.cia` : installez-le avec un gestionnaire de titres sur la console ; PocketVE apparaît ensuite dans le menu HOME.
- `PocketVE-0.10.0.3dsx` : copiez-le dans le dossier `/3ds/` de la carte SD et lancez-le depuis le Homebrew Launcher.
- Côté serveur : `tools/pocketve-setup.sh`, lancé en root sur le nœud Proxmox, crée un utilisateur et un jeton d'API dédiés et affiche un code QR à scanner dans PocketVE (`--readonly` pour un jeton en lecture seule).

## Sommes de contrôle (SHA-256)

```
6f9a1f8991706a57c1b55336344a74b3d7fad19169add54693e75d822ecb72f3  PocketVE-0.10.0.3dsx
947332cdc37651e1aa78d17ed4102752c401708e891396357979833778e40833  PocketVE-0.10.0.cia
```

Licence MIT, Copyright (c) 2026 NineToFiveNines. Composants tiers : `THIRD_PARTY_NOTICES.md`.
