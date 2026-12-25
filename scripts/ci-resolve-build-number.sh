#!/usr/bin/env bash
set -euo pipefail

# Atomically resolves and advances the monotonic build number for a Gauderio suite app
# using the hidden Git ref refs/notes/build-counter with --force-with-lease CAS retries.
#
# Environment variables:
#   APP_DIR         (required) Path to the checked-out application repository
#   INPUT_VERSION   (optional) Explicit version override from workflow_dispatch
#   REF_TYPE        (optional) Defaults to GITHUB_REF_TYPE
#   REF_NAME        (optional) Defaults to GITHUB_REF_NAME

if [ -z "${APP_DIR:-}" ]; then
    echo "::error::APP_DIR environment variable is required." >&2
    exit 1
fi

REF_TYPE="${REF_TYPE:-${GITHUB_REF_TYPE:-}}"
REF_NAME="${REF_NAME:-${GITHUB_REF_NAME:-}}"
INPUT_VERSION="${INPUT_VERSION:-}"

BASE_VERSION="$(sed -nE 's/^[[:space:]]*project\([[:space:]]*[^[:space:]]+[[:space:]]+VERSION[[:space:]]+([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' "${APP_DIR}/CMakeLists.txt" | head -n1)"
BASE_VERSION="${BASE_VERSION:-1.0.0}"

FILE_BN="1"
if [ -f "${APP_DIR}/build_number.txt" ]; then
    FILE_BN="$(tr -d '[:space:]' < "${APP_DIR}/build_number.txt")"
    FILE_BN="${FILE_BN:-1}"
fi
if ! [[ "${FILE_BN}" =~ ^[0-9]+$ ]]; then
    echo "::error::Invalid build_number.txt value '${FILE_BN}' in ${APP_DIR}." >&2
    exit 1
fi

RAW_VER=""
if [ -n "${INPUT_VERSION}" ]; then
    RAW_VER="${INPUT_VERSION#[vV]}"
elif [ "${REF_TYPE}" = "tag" ] && [ -n "${REF_NAME}" ]; then
    RAW_VER="${REF_NAME#[vV]}"
fi

EXPLICIT_BN=0
if [[ "${RAW_VER}" =~ ^[0-9]+\.[0-9]+\.[0-9]+\.([0-9]+)$ ]]; then
    EXPLICIT_BN="${BASH_REMATCH[1]}"
fi

NEXT_BN=0
(
    cd "${APP_DIR}"
    export GIT_AUTHOR_NAME="github-actions[bot]"
    export GIT_AUTHOR_EMAIL="41898282+github-actions[bot]@users.noreply.github.com"
    export GIT_COMMITTER_NAME="github-actions[bot]"
    export GIT_COMMITTER_EMAIL="41898282+github-actions[bot]@users.noreply.github.com"

    SUCCEEDED=0
    for ATTEMPT in 1 2 3 4 5; do
        OLD_SHA="$(git ls-remote origin refs/notes/build-counter 2>/dev/null | awk '{print $1}' | head -n1 || true)"
        REMOTE_BN=0
        if [ -n "${OLD_SHA}" ]; then
            git fetch --quiet --depth=1 origin refs/notes/build-counter
            NOTE_TXT="$(git log -1 --format=%B FETCH_HEAD 2>/dev/null | tr -d '[:space:]' || true)"
            if [[ "${NOTE_TXT}" =~ ^[0-9]+$ ]]; then
                REMOTE_BN="${NOTE_TXT}"
            fi
        fi

        MAX_BN="${FILE_BN}"
        if [ "${REMOTE_BN}" -gt "${MAX_BN}" ]; then
            MAX_BN="${REMOTE_BN}"
        fi
        CAND_BN=$((MAX_BN + 1))
        if [ "${EXPLICIT_BN}" -gt "${CAND_BN}" ]; then
            CAND_BN="${EXPLICIT_BN}"
        fi

        if [ "${CAND_BN}" -gt 65535 ]; then
            echo "::error::Build number ${CAND_BN} exceeds Win32 VS_VERSION_INFO uint16 limit (65535)." >&2
            exit 1
        fi

        EMPTY_TREE="$(git hash-object -t tree /dev/null)"
        NEW_COMMIT="$(printf '%s\n' "${CAND_BN}" | git commit-tree "${EMPTY_TREE}")"

        PUSH_ERR=""
        if [ -n "${OLD_SHA}" ]; then
            if PUSH_ERR="$(git push --force-with-lease="refs/notes/build-counter:${OLD_SHA}" origin "${NEW_COMMIT}:refs/notes/build-counter" 2>&1)"; then
                NEXT_BN="${CAND_BN}"
                SUCCEEDED=1
                break
            fi
        else
            if PUSH_ERR="$(git push origin "${NEW_COMMIT}:refs/notes/build-counter" 2>&1)"; then
                NEXT_BN="${CAND_BN}"
                SUCCEEDED=1
                break
            fi
        fi

        if printf '%s' "${PUSH_ERR}" | grep -Eqi '403|Permission to .* denied|Resource not accessible|authentication|Write access to repository not granted'; then
            echo "::notice::Read-only token (e.g. fork PR); using ephemeral build number ${CAND_BN}."
            NEXT_BN="${CAND_BN}"
            SUCCEEDED=1
            break
        fi

        echo "Attempt ${ATTEMPT}/5 to update refs/notes/build-counter failed: ${PUSH_ERR}" >&2
        if [ "${ATTEMPT}" -lt 5 ]; then
            sleep 1
        fi
    done

    if [ "${SUCCEEDED}" -ne 1 ]; then
        echo "::error::Failed to update refs/notes/build-counter after 5 attempts." >&2
        exit 1
    fi

    printf '%s\n' "${NEXT_BN}" > "${APP_DIR}/build_number.txt"
)

NEXT_BN="$(tr -d '[:space:]' < "${APP_DIR}/build_number.txt")"

if [ -n "${RAW_VER}" ]; then
    VERSION_OUT="${RAW_VER}"
    if [[ "${RAW_VER}" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
        FULL_VERSION_OUT="${RAW_VER}.${NEXT_BN}"
    else
        FULL_VERSION_OUT="${RAW_VER}"
    fi
else
    VERSION_OUT="${BASE_VERSION}.${NEXT_BN}"
    FULL_VERSION_OUT="${BASE_VERSION}.${NEXT_BN}"
fi

echo "Resolved build number: ${NEXT_BN} (base=${BASE_VERSION}, version=${VERSION_OUT}, full_version=${FULL_VERSION_OUT})"
{
    echo "build_number=${NEXT_BN}"
    echo "base_version=${BASE_VERSION}"
    echo "version=${VERSION_OUT}"
    echo "full_version=${FULL_VERSION_OUT}"
} >> "${GITHUB_OUTPUT:-/dev/null}"
