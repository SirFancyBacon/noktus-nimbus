"""Runs a workflow job's `run:` steps in order, as GitHub's runner would, inside tools/ci/linux.sh's container:
    steps.py <workflow> <job>
A step that `uses:` an action (the checkout) is left out: the working tree is mounted as it is. The step that installs packages with apt
is left out too, the image having installed them, but what it adds to $GITHUB_PATH is kept. Stops at the first step that fails."""

import os
import subprocess
import sys
import tempfile

import yaml


def main():
    workflow, job = sys.argv[1], sys.argv[2]
    steps = yaml.safe_load(open(workflow))["jobs"][job]["steps"]
    path_file = tempfile.NamedTemporaryFile(prefix="github_path", delete=False).name
    env = dict(os.environ, CI="true", GITHUB_ACTIONS="true", GITHUB_WORKSPACE=os.getcwd(), GITHUB_PATH=path_file)
    for step in steps:
        if "run" not in step:
            continue
        name = step.get("name", step["run"].splitlines()[0])
        script = step["run"]
        if "apt-get install" in script:
            script = "\n".join(line for line in script.splitlines() if "GITHUB_PATH" in line)
        # What earlier steps added to $GITHUB_PATH comes first, as on the runner.
        added = [line.strip() for line in open(path_file) if line.strip()]
        step_env = dict(env, PATH=":".join(reversed(added) if added else []) + (":" if added else "") + env["PATH"])
        print(f"::: {name}", flush=True)
        result = subprocess.run(["bash", "-e", "-o", "pipefail", "-c", script], cwd=step.get("working-directory", "."), env=step_env)
        if result.returncode != 0:
            print(f"::: failed: {name} (exit {result.returncode})", flush=True)
            return result.returncode
    print("::: every step passed", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
