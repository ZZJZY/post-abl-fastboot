#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
WORK="${WORK_DIR:-$HOME/edkii_tb522_work}"
export TMPDIR="${TMPDIR:-/tmp}"
export NUGET_PACKAGES="${WORK}/.nuget/packages"
export PYTHONNOUSERSITE=1
export PIP_USER=0
mkdir -p "${WORK}" "${WORK}/bin" "${NUGET_PACKAGES}"

PYTHON_BIN="${PYTHON_BIN:-python3.11}"
MU_ALOHA_REPO="${MU_ALOHA_REPO:-https://github.com/Project-Aloha/mu_aloha_platforms.git}"
MU_ALOHA_COMMIT="${MU_ALOHA_COMMIT:-14ef986c8dd29dd82ef3067a1ebaa9cdd02450c1}"
CLO_ABL_REPO="${CLO_ABL_REPO:-https://git.codelinaro.org/clo/la/abl/tianocore/edk2.git}"
CLO_ABL_TAG="${CLO_ABL_TAG:-KERNEL.PLATFORM.4.0.r1-15000-kernel.0}"
CLO_ABL_COMMIT="${CLO_ABL_COMMIT:-c63d5920b04d93c182adeb764d8befa796406ae6}"
NUGET_VERSION="${NUGET_VERSION:-8.0.1}"
NUGET_URL="${NUGET_URL:-https://dist.nuget.org/win-x86-commandline/v${NUGET_VERSION}/nuget.exe}"
NUGET_SHA256="${NUGET_SHA256:-9d5477e6945035f9200391f20e42446590f8eab173a0fef5dd34c00e6f2e67b7}"
NODE_VERSION="${NODE_VERSION:-24.24.0}"
NODE_SHA256_X64="${NODE_SHA256_X64:-e18f625c59096773a08eabc889e41a9b44a265478ca3ad36441b66f8216dde17}"
NODE_SHA256_ARM64="${NODE_SHA256_ARM64:-1d72b6c0f94bed300f455af7a57c373b1b899cf6768c51176b336a200db5de31}"

retry_cmd() {
  local attempt=1
  local max_attempts=3
  while true; do
    if "$@"; then
      return 0
    fi
    if [ "${attempt}" -ge "${max_attempts}" ]; then
      echo "ERROR: command failed after ${max_attempts} attempts: $*" >&2
      return 1
    fi
    echo "WARN: attempt ${attempt}/${max_attempts} failed; retrying in 10s..." >&2
    attempt=$((attempt + 1))
    sleep 10
  done
}

# 1. Provision pinned nuget.exe wrapper and verify SHA-256
if [ ! -f "${WORK}/bin/nuget.exe" ] || \
   ! echo "${NUGET_SHA256}  ${WORK}/bin/nuget.exe" | sha256sum -c --status; then
  echo "Downloading nuget.exe v${NUGET_VERSION}..."
  curl -fsSL --retry 3 --retry-delay 5 -o "${WORK}/bin/nuget.exe.tmp" "${NUGET_URL}"
  echo "${NUGET_SHA256}  ${WORK}/bin/nuget.exe.tmp" | sha256sum -c -
  mv -f "${WORK}/bin/nuget.exe.tmp" "${WORK}/bin/nuget.exe"
else
  echo "Verified cached nuget.exe (${NUGET_SHA256})"
fi

cat > "${WORK}/bin/nuget" << EOF
#!/usr/bin/env bash
exec /usr/bin/mono "${WORK}/bin/nuget.exe" "\$@"
EOF
chmod +x "${WORK}/bin/nuget"
export PATH="${WORK}/bin:${PATH}"

# 2. Provision clean Python 3.11 venv (isolated from system & ~/.local user-site)
if [ ! -f "${WORK}/venv/.ok" ] || ! "${WORK}/venv/bin/python3" --version >/dev/null 2>&1; then
  if ! command -v "${PYTHON_BIN}" >/dev/null 2>&1; then
    echo "ERROR: Required Python interpreter '${PYTHON_BIN}' not found in PATH." >&2
    exit 1
  fi
  rm -rf "${WORK}/venv"
  if "${PYTHON_BIN}" -m venv "${WORK}/venv" 2>/dev/null; then
    echo "Created ${PYTHON_BIN} venv with ensurepip"
  else
    echo "Creating ${PYTHON_BIN} venv without ensurepip and bootstrapping pip..."
    "${PYTHON_BIN}" -m venv --without-pip "${WORK}/venv"
    curl -fsSL --retry 3 --retry-delay 5 -o /tmp/get-pip.py https://bootstrap.pypa.io/get-pip.py
    "${WORK}/venv/bin/python3" /tmp/get-pip.py
  fi
  touch "${WORK}/venv/.ok"
fi

set +u
# shellcheck disable=SC1091
source "${WORK}/venv/bin/activate"
set -u
if [ "$(python3 -c 'import site, sys; print(sys.prefix == sys.base_prefix or site.ENABLE_USER_SITE)')" != "False" ]; then
  echo "ERROR: Activated Python is not isolated from user/system site-packages: $(which python3)" >&2
  exit 1
fi
echo "Using python: $(which python3) ($(python3 --version))"
echo "Using pip: $(which pip)"

# 2.5 Provision pinned Linux Node.js LTS (for Android OTA Bridge WebUI Vite build)
has_linux_node24() {
  local IFS=':' d ver major
  for d in "${WORK}/node/bin" $PATH; do
    [[ -z "$d" ]] && continue
    case "$d" in
      /mnt/*) continue ;;
    esac
    if [ -x "${d}/node" ] && [ -x "${d}/npm" ]; then
      ver="$("${d}/node" -v 2>/dev/null || true)"
      major="$(echo "$ver" | sed -n 's/^v\([0-9][0-9]*\)\..*/\1/p')"
      if [ -n "$major" ] && [ "$major" -ge 24 ]; then
        echo "Using Linux Node.js: ${d}/node (${ver})"
        return 0
      fi
    fi
  done
  return 1
}

if ! has_linux_node24; then
  case "$(uname -m)" in
    x86_64)  NODE_ARCH="x64";   NODE_SHA256="${NODE_SHA256_X64}" ;;
    aarch64) NODE_ARCH="arm64"; NODE_SHA256="${NODE_SHA256_ARM64}" ;;
    *)
      echo "ERROR: Unsupported Linux arch '$(uname -m)' for portable Node.js provisioning" >&2
      exit 1
      ;;
  esac
  NODE_TARBALL="node-v${NODE_VERSION}-linux-${NODE_ARCH}.tar.xz"
  NODE_URL="https://nodejs.org/dist/v${NODE_VERSION}/${NODE_TARBALL}"
  NODE_TMP="${TMPDIR}/${NODE_TARBALL}"
  echo "Downloading ${NODE_URL}..."
  retry_cmd curl -fsSL --retry 3 --retry-delay 5 -o "${NODE_TMP}" "${NODE_URL}"
  echo "${NODE_SHA256}  ${NODE_TMP}" | sha256sum -c -
  rm -rf "${WORK}/node" "${WORK}/.node.unpack.tmp"
  mkdir -p "${WORK}/.node.unpack.tmp"
  tar -xJf "${NODE_TMP}" -C "${WORK}/.node.unpack.tmp"
  mv "${WORK}/.node.unpack.tmp/node-v${NODE_VERSION}-linux-${NODE_ARCH}" "${WORK}/node"
  rm -rf "${WORK}/.node.unpack.tmp" "${NODE_TMP}"
  echo "Installed pinned Linux Node.js: $("${WORK}/node/bin/node" -v) (npm $(PATH="${WORK}/node/bin:${PATH}" "${WORK}/node/bin/npm" -v))"
fi

# 3. Clone & pin Project-Aloha/mu_aloha_platforms (+ shallow key submodules) and CodeLinaro ABL baseline
cd "${WORK}"
WORK_DIR="${WORK}" \
MU_ALOHA_REPO="${MU_ALOHA_REPO}" \
MU_ALOHA_COMMIT="${MU_ALOHA_COMMIT}" \
  bash "${SCRIPT_DIR}/init_mu_submodules.sh"

if [ ! -d "${WORK}/clo_abl_edk2/QcomModulePkg" ] || \
   [ "$(git -C "${WORK}/clo_abl_edk2" rev-parse HEAD 2>/dev/null || true)" != "${CLO_ABL_COMMIT}" ]; then
  rm -rf "${WORK}/clo_abl_edk2"
  retry_cmd env GIT_TERMINAL_PROMPT=0 git clone --depth 1 --branch "${CLO_ABL_TAG}" \
    "${CLO_ABL_REPO}" "${WORK}/clo_abl_edk2"
fi

ACTUAL_CLO_COMMIT="$(git -C "${WORK}/clo_abl_edk2" rev-parse HEAD)"
if [ "${ACTUAL_CLO_COMMIT}" != "${CLO_ABL_COMMIT}" ]; then
  echo "ERROR: clo_abl_edk2 HEAD (${ACTUAL_CLO_COMMIT}) != pinned (${CLO_ABL_COMMIT})" >&2
  exit 1
fi
echo "Pinned clo_abl_edk2 (${CLO_ABL_TAG}) at ${ACTUAL_CLO_COMMIT}"

cd "${WORK}/mu_aloha_platforms"

LOCK_FILE="${REPO_ROOT}/scripts/requirements.lock.txt"
if [ -f "${LOCK_FILE}" ]; then
  LOCK_HASH="$(sha256sum "${LOCK_FILE}" | awk '{print $1}')"
  PREV_LOCK_HASH="$(cat "${WORK}/venv/.lock_sha256" 2>/dev/null || true)"
  if [ "${LOCK_HASH}" != "${PREV_LOCK_HASH}" ]; then
    pip install -r "${LOCK_FILE}"
    printf '%s\n' "${LOCK_HASH}" > "${WORK}/venv/.lock_sha256"
  else
    echo "Locked Python dependencies already up-to-date (${LOCK_HASH:0:12})"
  fi
else
  pip install --upgrade -r pip-requirements.txt
fi

echo "=== Submodules status ==="
git submodule status
echo "=== Setup env complete (${WORK}) ==="
