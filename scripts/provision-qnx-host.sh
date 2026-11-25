#!/usr/bin/env bash
# Provisions the QNX build host end-to-end: prereqs, QNX Software Center
# (unattended), license activation, SDP 8.0 install, toolchain verify, and a
# best-effort QEMU boot smoke test. Idempotent: re-running skips finished
# phases. Secrets come only from .env (gitignored, never committed, never
# echoed); this script has no `set -x` on purpose.
#
# Manual prerequisites (everything else is automated):
#   1. myQNX account with the SDP 8.0 license accepted + deployed to it.
#   2. License key copied from the myQNX License Manager into .env.
#   3. Installer URL into .env: qnx.com -> Developers -> QNX Software Center ->
#      "QNX Software Center <ver> build <n> - Linux Hosts" -> right-click
#      Download Now, copy link address.
#
#   cp .env.example .env   # once; fill in
#   scripts/provision-qnx-host.sh [path/to/.env]
set -euo pipefail

usage() { sed -n '2,16p' "$0"; exit "${1:-0}"; }
[[ "${1:-}" == "--help" || "${1:-}" == "-h" ]] && usage 0

REPO="$(cd "$(dirname "$0")/.." && pwd)"
ENV_FILE="${1:-$REPO/.env}"
[[ -f "$ENV_FILE" ]] || { echo "no env file: $ENV_FILE (cp .env.example .env)"; exit 2; }
# shellcheck disable=SC1090  # user-chosen path, values never echoed
source "$ENV_FILE"

for v in MYQNX_USER MYQNX_PASSWORD QNX_LICENSE_KEY QNX_SETUP_URL \
    LINODE_HOST LINODE_USER SSH_KEY; do
  [[ -n "${!v:-}" ]] || { echo "missing $v in $ENV_FILE"; exit 2; }
done
SSH_KEY="${SSH_KEY/#\~/$HOME}"
[[ -f "$SSH_KEY" ]] || { echo "no ssh key: $SSH_KEY"; exit 2; }

sshq() {  # sshq CMD... : quiet batch ssh, no secret ever in argv (env file only)
  ssh -i "$SSH_KEY" -o BatchMode=yes -o ConnectTimeout=15 \
    "$LINODE_USER@$LINODE_HOST" "$@"
}

echo "--- preflight ---"
sshq 'echo remote-ok; df -h / | tail -1'
echo "target: $LINODE_USER@$LINODE_HOST ($(basename "$ENV_FILE"))"

# Ship credentials as a root-only env file over stdin (never in argv, never on
# local disk beyond .env). Deleted on success; kept (600, root-only) on failure
# with a loud note so a re-run or inspection still works.
echo "--- shipping credentials (root-only, stdin, deleted on success) ---"
{
  printf 'MYQNX_USER=%q\n' "$MYQNX_USER"
  printf 'MYQNX_PASSWORD=%q\n' "$MYQNX_PASSWORD"
  printf 'QNX_LICENSE_KEY=%q\n' "$QNX_LICENSE_KEY"
  printf 'QNX_SETUP_URL=%q\n' "$QNX_SETUP_URL"
  printf 'QNX_SETUP_SHA256=%q\n' "${QNX_SETUP_SHA256:-}"
} | sshq 'cat > ~/.qnx-provision.env && chmod 600 ~/.qnx-provision.env && echo shipped'

# All remote work below. Quoted heredoc: nothing expands locally, so no secret
# can leak into the local process list or logs. Remote failures abort the run.
rc=0
sshq <<'REMOTE_EOF' || rc=$?
set -euo pipefail
set -a
# shellcheck disable=SC1091
source ~/.qnx-provision.env
set +a
export DEBIAN_FRONTEND=noninteractive

echo "--- remote: prereqs ---"
apt-get update -qq 2>&1 | tail -1 || true
apt-get install -y -qq curl ca-certificates python3 qemu-system-x86 2>&1 | tail -1 || true
mkdir -p ~/.qnx
command -v curl >/dev/null && command -v python3 >/dev/null && echo prereqs-ok

CLT="$HOME/qnxinstall/qnxsoftwarecenter/qnxsoftwarecenter_clt"
if [[ ! -x "$CLT" ]]; then
  echo "--- remote: myQNX login + installer download ---"
  curl -sS --fail --cookie-jar ~/.qnx/myqnxcookies.auth \
    --form "userlogin=$MYQNX_USER" --form "password=$MYQNX_PASSWORD" \
    -X POST https://www.qnx.com/account/login.html -o /tmp/qnx-login.html
  echo logged-in
  rm -f ~/qnx-setup-lin.run
  curl -sS --fail -L --cookie ~/.qnx/myqnxcookies.auth "$QNX_SETUP_URL" -o ~/qnx-setup-lin.run
  echo downloaded
  GOT="$(sha256sum ~/qnx-setup-lin.run | cut -d' ' -f1)"
  if [[ -n "${QNX_SETUP_SHA256:-}" ]]; then
    [[ "$GOT" == "$QNX_SETUP_SHA256" ]] || { echo "SHA256 MISMATCH (got $GOT)"; exit 1; }
    echo "sha256 match"
  else
    echo "WARN: no QNX_SETUP_SHA256 in .env; got $GOT - compare with qnx.com"
  fi
  chmod +x ~/qnx-setup-lin.run
  echo "--- remote: unattended Software Center install ---"
  ~/qnx-setup-lin.run force-override disable-auto-start agree-to-license-terms ~/qnxinstall
else
  echo "--- remote: Software Center already installed, skipping download ---"
fi
[[ -x "$CLT" ]] || { echo "CLT missing after install: $CLT"; exit 1; }

echo "--- remote: license activation (key redacted below) ---"
redact() { python3 -c 'import os,sys; print(sys.stdin.read().replace(os.environ["QNX_LICENSE_KEY"], "[redacted]"))'; }
"$CLT" -syncLicenseKeys -myqnx.user="$MYQNX_USER" -myqnx.password="$MYQNX_PASSWORD" \
  -addLicenseKey "$QNX_LICENSE_KEY" -listLicenseKeys 2>&1 | redact | tail -5

if [[ -f "$HOME/qnx800/qnxsdp-env.sh" ]]; then
  echo "--- remote: SDP 8.0 already installed, skipping ---"
else
  echo "--- remote: SDP 8.0 mirror (slow, streams to keep ssh alive) ---"
  "$CLT" -mirror -myqnx.user="$MYQNX_USER" -myqnx.password="$MYQNX_PASSWORD" 2>&1 | tail -2
  echo "--- remote: SDP 8.0 install (slow) ---"
  "$CLT" -cleanInstall -mirrorBaseline qnx800 -installBaseline com.qnx.qnx800 \
    -destination ~/qnx800 -myqnx.user="$MYQNX_USER" -myqnx.password="$MYQNX_PASSWORD" 2>&1 | tail -2
fi
[[ -f "$HOME/qnx800/qnxsdp-env.sh" ]] || { echo "SDP env file missing"; exit 1; }

echo "--- remote: toolchain verify ---"
# shellcheck disable=SC1091
source ~/qnx800/qnxsdp-env.sh
command -v qcc >/dev/null || { echo "qcc not on PATH after sourcing env"; exit 1; }
echo "qcc: $(command -v qcc)"
echo "QNX_TARGET: ${QNX_TARGET:-<unset>}"
(qcc --version 2>&1 || qcc -V 2>&1 || true) | head -3

echo "--- remote: QEMU boot smoke test (best-effort) ---"
IFS_IMG="${QNX_TARGET:-$HOME/qnx800/target}/x86_64/boot/sys/bios.ifs"
if [[ -f "$IFS_IMG" ]]; then
  timeout 150 qemu-system-x86_64 -m 2048 -nographic -serial file:/tmp/qnx-smoke.log \
    -drive "file=$IFS_IMG,format=raw,if=ide" >/dev/null 2>&1 || true
  if grep -qi -m1 -E "login:|sh#|# $|qnx" /tmp/qnx-smoke.log 2>/dev/null; then
    echo "SMOKE PASS: shell text in serial log:"
    grep -i -m3 -E "login:|sh#|qnx" /tmp/qnx-smoke.log | head -3
  else
    echo "SMOKE INCONCLUSIVE: no shell text; inspect /tmp/qnx-smoke.log on host"
  fi
else
  echo "SMOKE SKIP: no stock IFS at $IFS_IMG (find it: find ~/qnx800 -name '*.ifs')"
fi
echo REMOTE_DONE
REMOTE_EOF

if [[ $rc -eq 0 ]]; then
  echo "--- deleting remote credentials ---"
  sshq 'rm -f ~/.qnx-provision.env ~/.qnx/myqnxcookies.auth /tmp/qnx-login.html && echo deleted'
  echo "DONE: SDP 8.0 provisioned. Next: codelab steps 9-11 (channel server, resmgr, demo image)."
else
  echo "FAILED with $rc. Remote ~/.qnx-provision.env KEPT (600, root-only) for inspection;"
  echo "re-running this script re-ships it. Delete with: ssh -i $SSH_KEY $LINODE_USER@$LINODE_HOST rm ~/.qnx-provision.env"
  exit $rc
fi
