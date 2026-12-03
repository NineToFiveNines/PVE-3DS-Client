# PVE-3DS-Client
A native Nintendo 3DS homebrew client for managing Proxmox Virtual Environment servers through the Proxmox API.

STATUS: IN DEVELOPMENT

Youtube : https://www.youtube.com/@NineToFiveNines

 Documentation :
   Note:
    - DEVELOPMENT_STATUS01.md

   Vidéo:
    - PROJECT PVE3DS-Client & Initial Development: https://youtu.be/ArMXGtvdSc4?si=mbu-2GJS_-JYhvw-



# PocketVE 0.10.0 — Installation Guide

**Project:** PocketVE  
**Developer:** NineToFiveNines  
**Version:** 0.10.0

---

## 1. Requirements

PocketVE requires:

- A compatible Nintendo 3DS family console.
- An SD or microSD card.
- A working homebrew environment.
- A Proxmox VE or Proxmox Backup Server instance.
- Network connectivity between the console and the server.

PocketVE communicates directly with the Proxmox API. No intermediary service or PocketVE account is required.

## 2. Download

PocketVE supports two installation formats:

| File | Purpose |
|---|---|
| `PocketVE-0.10.0.cia` | HOME Menu installation |
| `PocketVE-0.10.0.3dsx` | Homebrew Launcher installation |

Download the appropriate package from the official PocketVE distribution channel.

Always verify the SHA-256 checksum before installation.

### SHA-256 checksums

**CIA**

```text
947332cdc37651e1aa78d17ed4102752c401708e891396357979833778e40833
```

**3DSX**

```text
6f9a1f8991706a57c1b55336344a74b3d7fad19169add54693e75d822ecb72f3
```

## 3. Installation on Nintendo 3DS

### Method A — CIA installation

1. Download `PocketVE-0.10.0.cia`.
2. Copy the file to your SD card.
3. Insert the SD card into your Nintendo 3DS.
4. Launch FBI or another compatible title manager.
5. Navigate to the directory containing the CIA file.
6. Select `PocketVE-0.10.0.cia`.
7. Select Install CIA.
8. Wait for installation to finish.
9. Return to the HOME Menu.

PocketVE should now appear as an application on your HOME Menu.

### Method B — 3DSX installation

1. Download `PocketVE-0.10.0.3dsx`.
2. Insert your SD card into your computer.
3. Open the `3ds` directory.
4. Copy the PocketVE file into that directory.

Expected structure:

```text
SD:/
└── 3ds/
    └── PocketVE.3dsx
```

5. Safely eject the SD card.
6. Insert it into your Nintendo 3DS.
7. Launch Homebrew Launcher.
8. Select PocketVE.

## 4. Proxmox Server Configuration

PocketVE uses dedicated API credentials.

The repository includes an automated setup script:

```text
tools/pocketve-setup.sh
```

The script creates the required server-side account and API token, configures permissions and generates a QR code containing the connection information.

### 4.1 Proxmox VE

Copy the setup script to your Proxmox VE node.

Run it as root:

```bash
bash pocketve-setup.sh
```

The script automatically detects the Proxmox installation and its network address.

To specify the server address manually:

```bash
bash pocketve-setup.sh --pve --host 192.168.1.100
```

To create a read-only account instead:

```bash
bash pocketve-setup.sh --pve --readonly
```

The script creates:

- A dedicated `pocketve@pve` user.
- A dedicated `PocketVE` role.
- An API token named `pocketve`.
- The permissions required by PocketVE.
- A TLS public-key fingerprint.

The read-only option uses a restricted permission set for monitoring.

### 4.2 Proxmox Backup Server

For Proxmox Backup Server:

```bash
bash pocketve-setup.sh --pbs
```

The default PBS configuration uses read-only audit permissions.

For operations requiring datastore administration permissions:

```bash
bash pocketve-setup.sh --pbs --admin
```

The script creates the dedicated PBS user and API token.

### 4.3 QR code requirements

The setup script requires `qrencode` to display a terminal QR code.

If it is not installed:

```bash
bash pocketve-setup.sh --install-qrencode
```

Alternatively, display the connection URI as text:

```bash
bash pocketve-setup.sh --print-uri
```

The script must be executed as root on the corresponding Proxmox node.

**Security notice:** The QR code contains the API token secret. Treat it as a password. Do not publish, photograph for public sharing, or send it to untrusted parties.

## 5. Connecting PocketVE to Proxmox

After completing the server-side setup:

1. Launch PocketVE on your Nintendo 3DS.
2. Open the server configuration screen.
3. Select `Add server`.
4. Select `Scan QR code`.
5. Point the outer camera at the QR code displayed by the Proxmox server.
6. Wait for PocketVE to read the configuration.
7. Verify the server fingerprint.
8. Confirm the connection.

PocketVE will establish an HTTPS connection to the configured Proxmox API.

### TLS fingerprint verification

PocketVE uses public-key fingerprint verification.

Before trusting a server, compare its fingerprint with the fingerprint reported by the Proxmox server.

On Proxmox VE:

```bash
pvenode cert info
```

Do not trust an unexpected fingerprint change without verifying the server certificate.

## 6. Manual Server Configuration

QR configuration is recommended, but PocketVE also supports manual server entry.

Select:

`Add server` → `Enter manually`

Enter the following information:

| Field | Description |
|---|---|
| Name | Display name for the server |
| Host | Hostname or IPv4 address |
| Port | API port, normally 8006 for PVE |
| Token ID | Proxmox API token identifier |
| Secret | API token secret |

For Proxmox VE, the default API endpoint is:

```text
https://SERVER_ADDRESS:8006/api2/json
```

For Proxmox Backup Server, the default API port is `8007`.

## 7. Troubleshooting

### Server unreachable

Check:

- The server address.
- The configured API port.
- The Nintendo 3DS Wi-Fi connection.
- Firewall rules.
- Proxmox API availability.

### Token rejected

Check the token identifier, secret and assigned permissions.

If necessary, recreate the token using the setup script.

### Fingerprint mismatch

The certificate presented by the server does not match the fingerprint stored in the PocketVE profile.

Verify the certificate on the server before accepting a new fingerprint.

### QR code cannot be scanned

Check that:

- The QR code is complete and readable.
- The camera is available.
- The QR code was generated by `pocketve-setup.sh`.
- The console has sufficient memory available.

Manual configuration is available as an alternative.

## 8. Security and Credential Management

PocketVE is designed to operate directly against the user's infrastructure.

Important security properties include:

- HTTPS API communication.
- TLS public-key fingerprint verification.
- Server-bound API token credentials.
- Encrypted credential storage.
- Explicit confirmation when a server fingerprint changes.

Deleting a server profile from PocketVE removes its locally stored token secret. It does not revoke the API token on the Proxmox server.

To revoke a token, remove it directly from the corresponding Proxmox installation.

## 9. Additional Documentation

- [Project repository](https://github.com/NineToFiveNines/PVE-3DS-Client)
- [Development status](https://github.com/NineToFiveNines/PVE-3DS-Client/blob/main/DEVELOPMENT_STATUS01.md)
- [Third-party notices](https://github.com/NineToFiveNines/PVE-3DS-Client/blob/main/THIRD_PARTY_NOTICES.md)

---

**PocketVE**  
Developed by NineToFiveNines  
MIT License
