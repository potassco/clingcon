// The demo page running clingcon in the browser.

(() => {
  const BASE_URL = document.currentScript.src;
  const WORKER_URL = new URL("worker.js", BASE_URL);
  const MAX_OUTPUT = 1000000;

  // The Ace editor with the clingo mode, which needs the Python mode. The
  // clingo mode and the version of Ace are the ones used on potassco.org.
  const ACE_URL = "https://cdn.jsdelivr.net/npm/ace-builds@1.38.0/src-min-noconflict";
  const ACE_SCRIPTS = [
    {
      src: `${ACE_URL}/ace.js`,
      integrity: "sha384-5F6rjysQyLArzBmVsTX+yrxget7k03f9MDJ03bnKUFQX6Y7lKjlsMC48tqKOwrlJ",
    },
    {
      src: `${ACE_URL}/mode-python.js`,
      integrity: "sha384-j51e7jyptSVzmE/VlNa2e3wCIsYvHqgrgGrRcRAiB2uNRid+2mpR7fToC4O2GogV",
    },
    { src: new URL("mode-clingo.js", BASE_URL).href },
  ];

  const loadScript = ({ src, integrity }) =>
    new Promise((resolve, reject) => {
      const script = document.createElement("script");
      if (integrity !== undefined) {
        script.integrity = integrity;
        script.crossOrigin = "anonymous";
      }
      script.onload = resolve;
      script.onerror = () => reject(new Error(`could not load ${src}`));
      script.src = src;
      document.head.append(script);
    });

  // Load the editor once when the demo is opened for the first time.
  let ace = null;
  const loadAce = () => {
    ace ??= (async () => {
      for (const script of ACE_SCRIPTS) {
        await loadScript(script);
      }
      return window.ace;
    })();
    return ace;
  };

  // Replace the text area by an editor with syntax highlighting.
  //
  // The text area stays in sync with the editor.
  const createEditor = (ace, area) => {
    const elem = document.createElement("div");
    elem.className = "demo-editor";
    area.after(elem);
    area.hidden = true;
    const editor = ace.edit(elem, {
      value: area.value,
      mode: "ace/mode/clingo",
      minLines: 12,
      maxLines: 30,
      tabSize: 4,
      useSoftTabs: true,
      showPrintMargin: false,
      enableKeyboardAccessibility: true,
    });
    // the colors are defined in demo.css
    editor.setTheme({ cssClass: "ace-clingcon", cssText: "" });
    editor.textInput.setAriaOptions({ setLabel: true });
    editor.textInput.getElement().setAttribute("aria-label", area.getAttribute("aria-label"));
    editor.clearSelection();
    editor.session.on("change", () => {
      area.value = editor.getValue();
    });
    return editor;
  };

  // Split arguments at spaces respecting quotes.
  const splitArgs = (str) =>
    (str.match(/(?:[^\s"']|"[^"]*"|'[^']*')+/g) ?? []).map((arg) =>
      arg.replace(/"([^"]*)"|'([^']*)'/g, (_, a, b) => a ?? b),
    );

  // Encode text such that it can be used in the hash of a URL.
  const encode = (obj) => {
    const bytes = new TextEncoder().encode(JSON.stringify(obj));
    const str = Array.from(bytes, (byte) => String.fromCharCode(byte)).join("");
    return btoa(str).replaceAll("+", "-").replaceAll("/", "_").replaceAll("=", "");
  };

  const decode = (str) => {
    const bytes = atob(str.replaceAll("-", "+").replaceAll("_", "/"));
    return JSON.parse(new TextDecoder().decode(Uint8Array.from(bytes, (c) => c.charCodeAt(0))));
  };

  // The current worker is terminated if the page is left.
  let worker = null;
  let editor = null;

  const setup = () => {
    worker?.terminate();
    worker = null;
    editor?.destroy();
    editor = null;
    const root = document.getElementById("clingcon-demo");
    if (root === null) {
      return;
    }
    const get = (name) => root.querySelector(`[data-demo=${name}]`);
    const [select, program, args, run, stop, share, status, output] = [
      "example", "program", "args", "run", "stop", "share", "status", "output",
    ].map(get);
    const examples = new Map(
      Array.from(root.querySelectorAll("script[data-example]"), (elem) => [elem.dataset.example, elem]),
    );

    let ready = false;
    let running = false;
    let pending = false;
    let size = 0;

    const setProgram = (text) => {
      program.value = text;
      editor?.session.setValue(text);
    };

    const update = (text) => {
      run.disabled = running || pending;
      stop.disabled = !running && !pending;
      status.textContent = text;
    };

    const start = () => {
      ready = false;
      const current = new Worker(WORKER_URL);
      worker = current;
      const finish = (text) => {
        running = false;
        pending = false;
        current.terminate();
        if (worker === current) {
          update(text);
        }
      };
      current.onerror = () => finish("clingcon could not be loaded");
      current.onmessage = ({ data }) => {
        if (worker !== current) {
          return;
        }
        if (data.type === "ready") {
          ready = true;
          if (pending) {
            execute();
          }
        } else if (data.type === "output") {
          size += data.text.length;
          output.append(data.text);
          if (size > MAX_OUTPUT) {
            finish("stopped because there is too much output");
            start();
          }
        } else if (data.type === "error") {
          output.append(`${data.text}\n`);
          finish("clingcon failed");
          start();
        } else {
          // the next run starts with a clean state
          finish("finished");
          start();
        }
      };
    };

    const execute = () => {
      pending = false;
      running = true;
      update("running");
      worker.postMessage({ program: program.value, args: splitArgs(args.value) });
    };

    const request = () => {
      if (running || pending) {
        return;
      }
      output.textContent = "";
      size = 0;
      if (ready) {
        execute();
      } else {
        pending = true;
        update("loading");
        // retry if loading failed before
        worker.terminate();
        start();
      }
    };

    const load = (name) => {
      const example = examples.get(name) ?? examples.values().next().value;
      select.value = example.dataset.example;
      setProgram(`${example.textContent.trim()}\n`);
      args.value = example.dataset.args ?? "";
      output.textContent = "";
      update("");
    };

    const loadLocation = () => {
      if (location.hash.startsWith("#program=")) {
        try {
          const shared = decode(location.hash.slice("#program=".length));
          setProgram(String(shared.program));
          args.value = String(shared.args);
          select.value = "";
          update("");
          return;
        } catch {
          // fall back to the example if the link is broken
        }
      }
      load(new URLSearchParams(location.search).get("example"));
    };

    for (const [name, example] of examples) {
      select.add(new Option(example.dataset.title, name));
    }
    select.addEventListener("change", () => {
      history.replaceState(null, "", `?example=${encodeURIComponent(select.value)}`);
      load(select.value);
    });
    run.addEventListener("click", request);
    stop.addEventListener("click", () => {
      worker.terminate();
      running = false;
      pending = false;
      start();
      update("stopped");
    });
    share.addEventListener("click", async () => {
      const hash = encode({ program: program.value, args: args.value });
      history.replaceState(null, "", `${location.pathname}#program=${hash}`);
      try {
        await navigator.clipboard.writeText(location.href);
        status.textContent = "link copied";
      } catch {
        status.textContent = "the link is in the address bar";
      }
    });
    root.addEventListener("keydown", (event) => {
      if (event.key === "Enter" && (event.ctrlKey || event.metaKey)) {
        event.preventDefault();
        request();
      }
      // do not trigger the keyboard shortcuts of the website
      event.stopPropagation();
    });

    start();
    loadLocation();
    loadAce().then(
      (ace) => {
        // the page might have been left in the meantime
        if (root.isConnected && editor === null) {
          editor = createEditor(ace, program);
        }
      },
      // the text area is good enough without the editor
      (error) => console.warn(error),
    );
  };

  // Pages are replaced without reloading if instant navigation is enabled.
  if (typeof document$ !== "undefined") {
    document$.subscribe(setup);
  } else {
    document.addEventListener("DOMContentLoaded", setup);
  }
})();
