#!/bin/bash
#
# Install the clingcon package from a local channel together with different
# Python versions and test it.
#
# usage: test.sh <channel> <clingo-channel> <version>...

set -euo pipefail

channel="$1"
clingo_channel="$2"
shift 2

root="$(dirname "$0")/../.."
# NOTE: the shell function is not available in scripts
conda="${CONDA_EXE:-conda}"

for version in "$@"; do
    echo "testing with python ${version}"
    env="clingcon-test-${version}"
    "${conda}" create -y -n "${env}" --override-channels --strict-channel-priority \
        -c "${channel}" -c "${clingo_channel}" -c conda-forge "python=${version}" clingcon pytest
    "${conda}" run -n "${env}" --no-capture-output python "${root}/scripts/conda/run_test.py"
    "${conda}" run -n "${env}" --no-capture-output python -m pytest -q "${root}/lib/python-api/tests"
done
