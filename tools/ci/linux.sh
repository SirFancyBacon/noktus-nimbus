#!/usr/bin/env bash
# Runs the CI's Linux job (.github/workflows/pc.yml, "Build and test (Linux x64)") on this machine, in a container of the Ubuntu its runner
# uses, whatever this machine runs:
#   tools/ci/linux.sh
# The packages and the steps are read from the workflow, so they are the CI's own: the image installs the packages its install step
# names, and tools/ci/steps.py runs the job's other steps in order, as the runner would, stopping at the first that fails. The working
# tree is built as it is (its submodules at their pins: git submodule update --init tools/kazarov), into port/build/pc as the job builds,
# a folder for these runs alone (its CMake cache holds the container's paths). Podman is used where there is one, Docker otherwise. No
# GPU is passed in, so the tests run on lavapipe as on the runner.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
workflow=$root/.github/workflows/pc.yml

# The runner checks the submodules out at their pins: refuse a tree where one isn't (git prefixes - for missing, + for moved, U for unmerged).
if git -C "$root" submodule status | grep -q '^[-+U]'; then
    echo "ci: a submodule isn't at its pin (git submodule update --init tools/kazarov):" >&2
    git -C "$root" submodule status | grep '^[-+U]' >&2
    exit 1
fi

# The packages after `apt-get install -y` in the workflow, the lines its backslashes join.
packages=$(python3 - "$workflow" <<'EOF'
import re, sys
text = open(sys.argv[1]).read().replace("\\\n", " ")
found = re.findall(r"apt-get install -y ([^\n]*)", text)
if len(found) != 1:
    sys.exit("ci: expected one apt-get install in the workflow, found %d" % len(found))
print(" ".join(found[0].split()))
EOF
)

if command -v podman >/dev/null 2>&1; then
    engine=podman
    # As this user inside too, as the runner's steps run unprivileged: root would pass permission checks the runner fails.
    run_as=(--userns=keep-id --user "$(id -u):$(id -g)" --env HOME=/tmp)
else
    engine=docker
    run_as=(--user "$(id -u):$(id -g)" --env HOME=/tmp)
fi
image=noktus-ci-linux:26.04
# The image keeps the packages it was built with; NO_CACHE=1 builds it again with Ubuntu's current ones, as the runner installs them.
cache=()
[ "${NO_CACHE:-0}" = 1 ] && cache=(--no-cache)
"$engine" build "${cache[@]}" --tag "$image" --build-arg "PACKAGES=$packages" --file "$here/Containerfile" "$here"
# The runner has 4 cores; this machine may have many more and too little memory for a job each.
"$engine" run --rm "${run_as[@]}" --volume "$root:/src" --workdir /src \
    --env CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-6}" \
    "$image" python3 tools/ci/steps.py .github/workflows/pc.yml build
