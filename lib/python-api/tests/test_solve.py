import gc

from clingcon import create_theory
from clingo.control import Control
from clingo.core import Library, Logger
from clingo.theory import Theory


def test_solve():
    """
    Test theory functionality.
    """
    lib = Library()
    thy = Theory(lib, create_theory())

    ctl = Control(lib)
    thy.register(ctl)
    thy.rewrite_string(
        lib, ctl, "a. b. c. &sum{x} = 0. &sum {y} <= 1. &diff{x - y} <= -1."
    )
    ctl.ground()
    thy.prepare(ctl)

    models = []

    def on_model(model):
        nonlocal models
        thy.on_model(model)
        ass = thy.assignment(model.thread_id)
        models.append(
            (
                [str(sym) for sym in sorted(model.symbols(shown=True))],
                [(str(sym), val) for sym, val in sorted(ass)],
            )
        )

    ctl.solve(on_model=on_model)

    assert models == [
        (["a", "b", "c", "__csp(x,0)", "__csp(y,1)"], [("x", 0), ("y", 1)])
    ]

    gc.collect()


def test_exception():
    """
    Test solving again after an exception in one of multiple threads.
    """
    prg = """
    &dom { 0..9 } = x(K) :- K = 1..4.
    { a(1..4) }.
    &sum { x(K) } <= 5 :- a(K).
    &sum { x(K) : K = 1..4 } = 18.
    #program step.
    &sum { x(1); x(2) } >= 9.
    """

    def solve(inject: bool) -> int:
        lib = Library()
        thy = Theory(lib, create_theory())
        # Note: The last option works around a clasp problem when solving more
        # than once with threads (see LEARN_EXPLICIT in the solver tests).
        ctl = Control(lib, ["0", "-t4", "--learn-explicit"])
        thy.register(ctl)
        thy.rewrite_string(lib, ctl, prg)

        def on_model(model):
            # Note: exceptions in the first thread are not handled by clasp
            if inject and model.thread_id > 0:
                raise RuntimeError("injected")

        ctl.ground([("base", [])])
        thy.prepare(ctl)
        try:
            ctl.solve(on_model=on_model)
        except RuntimeError:
            assert inject

        num = 0

        def count(_):
            nonlocal num
            num += 1

        ctl.ground([("step", [])])
        thy.prepare(ctl)
        ctl.solve(on_model=count)
        return num

    num = solve(False)
    assert num > 0
    assert solve(True) == num
    gc.collect()


def test_warn_record():
    """
    Test that there is a warning if enumeration by recording is selected after
    constraints have been added.
    """
    messages = []
    lib = Library()
    thy = Theory(lib, create_theory())
    logger = Logger(lambda msg: messages.append(msg.text))
    ctl = Control(lib, ["0"], logger=logger)
    thy.register(ctl)
    thy.rewrite_string(
        lib, ctl, "{a}. &dom { 0..3 } = x. &sum { x } >= 2 :- a. #program step. {b}."
    )

    def solve(part: str) -> None:
        ctl.ground([(part, [])])
        thy.prepare(ctl)
        ctl.solve()

    solve("base")
    assert not messages
    ctl.config.solve.enum_mode.value = "record"
    solve("step")
    assert len(messages) == 1
    assert "--enum-mode=record" in messages[0]
    # there is just one warning
    solve("other")
    assert len(messages) == 1
    gc.collect()
