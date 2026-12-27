---
icon: material/play-circle
hide:
  - navigation
  - toc
---

# Demo

Run *clingcon* directly in your browser. Select an example or write your own
program. Everything is computed on your machine; programs are not sent to a
server.

<div id="clingcon-demo" markdown="0">
<div class="demo-bar">
<label>Example <select data-demo="example"></select></label>
<label class="demo-grow">Options <input type="text" data-demo="args" spellcheck="false" autocomplete="off" autocapitalize="off"></label>
</div>
<textarea data-demo="program" aria-label="Program" spellcheck="false" autocomplete="off" autocapitalize="off"></textarea>
<div class="demo-bar">
<button type="button" class="md-button md-button--primary" data-demo="run" title="Ctrl+Enter">Run</button>
<button type="button" class="md-button" data-demo="stop" disabled>Stop</button>
<button type="button" class="md-button" data-demo="share">Share</button>
<span data-demo="status" role="status"></span>
</div>
<pre class="demo-output" data-demo="output" aria-label="Output" tabindex="0"></pre>
<script type="text/plain" data-example="scheduling" data-title="Scheduling" data-args="--quiet=1">
--8<-- "docs/assets/demo/scheduling.lp"
</script>
<script type="text/plain" data-example="send-more-money" data-title="Send More Money" data-args="0">
--8<-- "examples/send-more-money/encoding.lp"
</script>
<script type="text/plain" data-example="n-queens" data-title="N-Queens" data-args="-c n=8">
--8<-- "examples/n-queens/encoding.lp"
</script>
<script type="text/plain" data-example="knapsack" data-title="Knapsack" data-args="--quiet=1">
--8<-- "examples/knapsack/knapsack.lp"
</script>
<script type="text/plain" data-example="golomb-ruler" data-title="Golomb Ruler" data-args="">
--8<-- "examples/golomb-ruler/golomb.lp"
</script>
<script type="text/plain" data-example="flow-shop" data-title="Flow Shop" data-args="--quiet=1">
--8<-- "examples/flowshop/fsI.lp"

--8<-- "examples/flowshop/fsO.lp"
</script>
<script type="text/plain" data-example="capacity" data-title="Capacity" data-args="--quiet=1">
--8<-- "examples/priorities/encoding.lp"
</script>
</div>

The options are the ones of the [command line](solving/cli.md). For example, use
`0` to compute all solutions or `--stats` to print statistics. Press
++ctrl+enter++ to run the program. Button *Share* creates a link that contains the
program and the options. The [examples](examples/index.md) section explains the
encodings.

!!! note
    The demo uses a WebAssembly version of *clingcon*, which is slower than the
    regular one and supports neither threads nor Python scripts. For larger
    problems, [install](use/installation.md) *clingcon*.
