#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
# PocketVE server setup: creates an API user + token on a Proxmox VE or Proxmox Backup Server node
# and shows a QR code to scan with PocketVE (Add server > Scan QR).
# Usage (as root on the node): bash pocketve-setup.sh [--host NAME|IP] [--readonly|--admin] [--rotate]
#                                                      [--pve|--pbs] [--print-uri] [--install-qrencode]
set -euo pipefail

HOST="" READONLY=0 ADMIN=0 ROTATE=0 KIND="" PRINT_URI=0 INSTALL_QR=0
while [ $# -gt 0 ]; do
	case "$1" in
	--host) [ $# -ge 2 ] || { echo "--host needs a value" >&2; exit 2; }; HOST="$2"; shift ;;
	--readonly) READONLY=1 ;;
	--admin) ADMIN=1 ;;
	--rotate) ROTATE=1 ;;
	--pve) KIND=pve ;;
	--pbs) KIND=pbs ;;
	--print-uri) PRINT_URI=1 ;;
	--install-qrencode) INSTALL_QR=1 ;;
	-h|--help) sed -n '4,7p' "$0" | cut -c3-; exit 0 ;;
	*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
	shift
done

die() { echo "error: $*" >&2; exit 1; }

[ "$READONLY" -eq 0 ] || [ "$ADMIN" -eq 0 ] || die "--readonly and --admin cannot be combined"

[ "$(id -u)" -eq 0 ] || die "run this script as root on the Proxmox node"
command -v openssl >/dev/null || die "openssl is required"

if [ -z "$KIND" ]; then
	if command -v pveum >/dev/null; then KIND=pve
	elif command -v proxmox-backup-manager >/dev/null; then KIND=pbs
	else die "neither Proxmox VE (pveum) nor Proxmox Backup Server (proxmox-backup-manager) found"; fi
fi

if [ -z "$HOST" ]; then
	HOST="$(hostname -I 2>/dev/null | awk '{for (i = 1; i <= NF; i++) if ($i ~ /^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$/ && $i !~ /^(127|169\.254)\./) { print $i; exit }}')"
	[ -n "$HOST" ] || die "cannot detect an IPv4 address of the node, use --host"
fi
case "$HOST" in *$'\n'*) die "bad --host value" ;; esac
printf '%s' "$HOST" | grep -Eq '^[A-Za-z0-9]([A-Za-z0-9.-]{0,61}[A-Za-z0-9])?$' || die "bad --host value (name or IPv4, no scheme or port)"

if [ "$KIND" = pve ]; then
	command -v pveum >/dev/null || die "pveum not found: this is not a Proxmox VE node"
	[ "$ADMIN" -eq 0 ] || die "--admin is for a Proxmox Backup Server (DatastoreAdmin); a Proxmox VE token already gets the actions of PocketVE. Run without --admin (or with --readonly). Nothing was changed"
	PORT=8006
	USER_ID="pocketve@pve"
	CERT=/etc/pve/local/pveproxy-ssl.pem
	[ -r "$CERT" ] || CERT=/etc/pve/local/pve-ssl.pem
	ROLE=PocketVE
	PRIVS="VM.Audit VM.PowerMgmt VM.Console VM.Snapshot VM.Snapshot.Rollback VM.Backup VM.Allocate VM.Clone VM.Config.Disk VM.Config.CPU VM.Config.Memory VM.Config.Network VM.Config.Options VM.Config.HWType VM.Config.CDROM VM.Migrate Datastore.Audit Datastore.AllocateSpace Datastore.AllocateTemplate Sys.Audit Sys.Console SDN.Use"
	if [ "$READONLY" -eq 1 ]; then
		ROLE=PocketVE-RO
		PRIVS="VM.Audit Datastore.Audit Sys.Audit Pool.Audit SDN.Audit"
	fi
else
	command -v proxmox-backup-manager >/dev/null || die "proxmox-backup-manager not found: this is not a Proxmox Backup Server"
	PORT=8007
	USER_ID="pocketve@pbs"
	CERT=/etc/proxmox-backup/proxy.pem
fi
TOKEN_NAME=pocketve
TOKEN_ID="$USER_ID!$TOKEN_NAME"
[ -r "$CERT" ] || die "server certificate not found: $CERT"

spki_pin() { openssl x509 -pubkey -noout | openssl pkey -pubin -outform der | openssl dgst -sha256 -binary | openssl base64 -A; }
PIN="$(spki_pin < "$CERT")" || die "could not read the certificate $CERT"
SERVED="$(timeout 10 openssl s_client -connect "127.0.0.1:$PORT" -servername "$HOST" </dev/null 2>/dev/null | spki_pin)" || SERVED=""
[ "${#PIN}" -eq 44 ] || die "could not compute the certificate fingerprint"
[ "$SERVED" = "$PIN" ] || die "the certificate served on port $PORT differs from $CERT (or the service is not answering). The QR code is for THIS node only: a reverse proxy or a per-node certificate in a cluster needs the setup script run on each node"

if [ "$KIND" = pve ]; then
	TOKENS="$(pvesh get "/access/users/$USER_ID/token" --output-format json 2>/dev/null || true)"
	TOKEN_EXISTS_RE="\"tokenid\" *: *\"$TOKEN_NAME\""
else
	PBM=proxmox-backup-manager
	TOKENS="$($PBM user list-tokens "$USER_ID" --output-format json 2>/dev/null || true)"
	TOKEN_EXISTS_RE="\"token-name\" *: *\"$TOKEN_NAME\""
fi
if grep -Eq "$TOKEN_EXISTS_RE" <<< "$TOKENS"; then
	[ "$ROTATE" -eq 1 ] || die "token $TOKEN_ID already exists; its secret cannot be shown again. Re-run with --rotate to replace it (apps using the old secret stop working). Nothing was changed"
fi

HAVE_QR=0
command -v qrencode >/dev/null && HAVE_QR=1
if [ "$HAVE_QR" -eq 0 ] && [ "$INSTALL_QR" -eq 1 ]; then
	apt-get install -y qrencode >/dev/null && HAVE_QR=1 || echo "note: could not install qrencode" >&2
fi
if [ "$HAVE_QR" -eq 0 ] && [ "$PRINT_URI" -eq 0 ]; then
	die "qrencode is not installed. Re-run with --install-qrencode (apt-get install qrencode), or with --print-uri to get the text form of the code. Nothing was changed"
fi

CREATED=""
cleanup() {
	[ -n "$CREATED" ] || return 0
	echo "error: setup failed after the token was created; removing it" >&2
	if [ "$KIND" = pve ]; then pveum user token remove "$USER_ID" "$TOKEN_NAME" >/dev/null 2>&1 || true
	else proxmox-backup-manager user delete-token "$USER_ID" "$TOKEN_NAME" >/dev/null 2>&1 || true; fi
}
trap cleanup EXIT

json_value() { sed -n 's/.*"value" *: *"\([A-Za-z0-9-]*\)".*/\1/p' | head -n 1; }

if [ "$KIND" = pve ]; then
	KNOWN="$(pvesh get /access/roles/Administrator --output-format json | grep -o '"[A-Za-z]*\.[A-Za-z.]*"' | tr -d '"' || true)"
	PRIV_LIST=""
	for p in $PRIVS; do
		if grep -qx "$p" <<< "$KNOWN"; then PRIV_LIST="${PRIV_LIST:+$PRIV_LIST,}$p"
		else echo "note: privilege $p is unknown on this version, skipped" >&2; fi
	done
	[ -n "$PRIV_LIST" ] || die "no usable privilege found"

	ROLES="$(pveum role list --noborder 2>/dev/null | awk '{print $1}' || true)"
	if grep -qx "$ROLE" <<< "$ROLES"; then
		pveum role modify "$ROLE" -privs "$PRIV_LIST"
	else
		pveum role add "$ROLE" -privs "$PRIV_LIST"
	fi
	pvesh get "/access/users/$USER_ID" >/dev/null 2>&1 || pveum user add "$USER_ID" --comment "PocketVE 3DS client"
	pveum acl modify / --users "$USER_ID" --roles "$ROLE"
	OTHER=PocketVE-RO
	[ "$ROLE" = PocketVE-RO ] && OTHER=PocketVE
	pveum acl delete / --users "$USER_ID" --roles "$OTHER" >/dev/null 2>&1 || true

	grep -Eq "$TOKEN_EXISTS_RE" <<< "$TOKENS" && pveum user token remove "$USER_ID" "$TOKEN_NAME"
	CREATED=1
	OUT="$(pveum user token add "$USER_ID" "$TOKEN_NAME" --privsep 0 --output-format json)"
	SECRET="$(json_value <<< "$OUT")"
	OUT=""
	[ -n "$SECRET" ] || die "the server did not return a token secret"
else
	USERS="$($PBM user list --output-format json)"
	grep -Eq "\"userid\" *: *\"$USER_ID\"" <<< "$USERS" || $PBM user create "$USER_ID" --comment "PocketVE 3DS client"
	grep -Eq "$TOKEN_EXISTS_RE" <<< "$TOKENS" && $PBM user delete-token "$USER_ID" "$TOKEN_NAME"
	CREATED=1
	OUT="$($PBM user generate-token "$USER_ID" "$TOKEN_NAME" --output-format json 2>/dev/null || $PBM user generate-token "$USER_ID" "$TOKEN_NAME")"
	SECRET="$(json_value <<< "$OUT")"
	OUT=""
	[ -n "$SECRET" ] || die "the server did not return a token secret"
	for A in "$USER_ID" "$TOKEN_ID"; do
		$PBM acl update / Audit --auth-id "$A"
		$PBM acl update /datastore DatastoreAudit --auth-id "$A"
		$PBM acl update /datastore DatastorePowerUser --auth-id "$A" --delete true >/dev/null 2>&1 || true
		if [ "$ADMIN" -eq 1 ]; then
			$PBM acl update /datastore DatastoreAdmin --auth-id "$A"
		else
			$PBM acl update /datastore DatastoreAdmin --auth-id "$A" --delete true >/dev/null 2>&1 || true
		fi
	done
fi

uri_enc() { printf '%s' "$1" | sed -e 's/%/%25/g' -e 's/@/%40/g' -e 's/!/%21/g' -e 's/+/%2B/g' -e 's#/#%2F#g' -e 's/=/%3D/g'; }
URI="pocketve://v1?h=$(uri_enc "$HOST")&p=$PORT&t=$(uri_enc "$TOKEN_ID")&s=$(uri_enc "$SECRET")&f=$(uri_enc "$PIN")&k=$KIND"
unset SECRET

echo
if [ "$HAVE_QR" -eq 1 ]; then
	printf '%s' "$URI" | qrencode -t ANSIUTF8 -l M
fi
if [ "$PRINT_URI" -eq 1 ]; then printf '\n%s\n' "$URI"; fi
unset URI
CREATED=""

echo
if [ "$KIND" = pve ]; then echo "Server      : Proxmox VE ($ROLE)"; else echo "Server      : Proxmox Backup Server"; fi
echo "Host        : $HOST:$PORT"
echo "User        : $USER_ID"
echo "Token id    : $TOKEN_ID"
echo "Fingerprint : $PIN"
if [ "$READONLY" -eq 1 ] && [ "$KIND" = pve ]; then echo "Access      : read-only"; fi
if [ "$KIND" = pbs ]; then
	if [ "$ADMIN" -eq 1 ]; then echo "Access      : DatastoreAdmin (verify and garbage collection allowed)"
	else echo "Access      : DatastoreAudit (read-only; re-run with --admin --rotate for verify / GC)"; fi
fi
if [ "$KIND" = pbs ]; then
	PER_DS="$($PBM acl list --output-format json 2>/dev/null | tr '{' '\n' | grep -F "\"$USER_ID" \
		| grep -Eo '"path" *: *"/datastore/[^"]+"' | sed 's/.*"\(\/datastore\/[^"]*\)"$/\1/' | sort -u || true)"
	if [ -n "$PER_DS" ]; then
		echo "Note        : $USER_ID also has ACLs on: $(echo $PER_DS)"
		echo "              they still apply; remove them with: proxmox-backup-manager acl update <path> <role> --auth-id $USER_ID --delete true"
	fi
fi
echo
echo "Scan this with PocketVE: Add server > Scan QR code."
echo "The token secret is shown only in this QR code; it is not stored anywhere on this server."
