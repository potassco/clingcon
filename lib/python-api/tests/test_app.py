"""
Test the clingcon application.
"""

import json
import subprocess
import sys


def run_app(*args: str, program: str = "") -> subprocess.CompletedProcess[str]:
    """
    Run the application in a separate process.

    The application cannot run in the test process because it reads the
    command line from sys.argv, exits the process, and might exit on the C
    level.
    """
    return subprocess.run(
        [sys.executable, "-c", "import clingcon; clingcon._pyclingcon()", *args],
        input=program,
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )


def test_version():
    """
    Test printing the version.
    """
    res = run_app("--version")
    assert res.returncode == 0
    assert res.stdout.startswith("clingcon version ")


def test_sat():
    """
    Test solving a satisfiable program.
    """
    res = run_app("--outf=2", "0", program="&dom { 1..2 } = x. &sum { x } >= 2. {p}.")
    assert res.returncode == 30
    out = json.loads(res.stdout)
    assert out["Result"] == "SATISFIABLE"
    models = sorted(sorted(wit["Value"]) for wit in out["Call"][0]["Witnesses"])
    assert models == [["__csp(x,2)"], ["__csp(x,2)", "p"]]


def test_unsat():
    """
    Test solving an unsatisfiable program.
    """
    res = run_app("--outf=2", program="&dom { 1..2 } = x. &sum { x } >= 3.")
    assert res.returncode == 20
    assert json.loads(res.stdout)["Result"] == "UNSATISFIABLE"


def test_invalid_numbers():
    """
    Test options with invalid numbers.
    """
    for option, value in (
        ("--detect-cycles", "-1"),
        ("--detect-cycles", "x"),
        ("--detect-cycles", "99999999999"),
        ("--opt-limit", "-1"),
        ("--opt-limit", "1,,2"),
        ("--translate-clauses", "10,-1"),
        ("--opt-scheme", "bisect,x"),
    ):
        res = run_app(f"{option}={value}")
        assert res.returncode not in (0, 10, 30), (option, value)
        assert "invalid value" in res.stdout + res.stderr, (option, value)


INCMODE = """\
#include <incmode>.
&sum { x(0) } = 0.
#program step(t).
&sum { x(t); -x(t-1) } <= 2.
#program check(t).
&sum { x(t) } = 5 :- query(t).
"""


def test_incmode():
    """
    Test incremental solving.
    """
    res = run_app("--outf=2", program=INCMODE)
    assert res.returncode == 10, res.stderr
    calls = json.loads(res.stdout)["Call"]
    assert len(calls) == 4
    assert "__csp(x(3),5)" in calls[-1]["Witnesses"][-1]["Value"]


MAIN = """\
#script (python)
def main(lib, ctl):
    ctl.ground()
    ctl.solve()
    ctl.ground([("step", [])])
    ctl.solve()
#end.
{ a }.
&sum { x } <= 12 :- a.
&sum { x } <= 8 :- not a.
&maximize { x }.
#program step.
&sum { x } <= 9.
"""


def test_main():
    """
    Test optimization with a main function solving multiple times.
    """
    res = run_app("--outf=2", "0", program=MAIN)
    assert res.returncode == 30, res.stderr
    calls = json.loads(res.stdout)["Call"]
    values = [call["Witnesses"][-1]["Value"] for call in calls]
    assert "__csp(x,12)" in values[0]
    assert "__csp(x,9)" in values[1]


def test_error():
    """
    Test passing an unknown option.
    """
    res = run_app("--unknown-option")
    assert res.returncode == 65
    assert "unknown option" in res.stderr
