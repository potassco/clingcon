// Test the web version of clingcon by solving some of the examples.
//
// usage: node run.cjs <path to clingcon.js> <path to examples>

const assert = require("node:assert");
const fs = require("node:fs");
const path = require("node:path");

const [script, examples] = process.argv.slice(2);
const createModule = require(path.resolve(script));

// Run clingcon with the given files and arguments and return its output.
const run = async (files, args) => {
  const output = [];
  const clingcon = await createModule({
    print: (text) => output.push(text),
    printErr: (text) => output.push(text),
  });
  const vec = new clingcon.StringVec();
  for (const [name, content] of Object.entries(files)) {
    clingcon.FS.writeFile(name, content);
    vec.push_back(name);
  }
  args.forEach((arg) => vec.push_back(arg));
  const code = clingcon.run_default(vec);
  vec.delete();
  return { code, output: output.join("\n") };
};

const example = (name) => fs.readFileSync(path.join(examples, name), "utf8");

const main = async () => {
  let res = await run({ "encoding.lp": example("send-more-money/encoding.lp") }, ["0"]);
  assert.strictEqual(res.code, 30, res.output);
  assert.match(res.output, /d=7 e=5 m=1 n=6 o=0 r=8 s=9 y=2/);
  assert.match(res.output, /Models +: 1\n/);

  res = await run(
    { "fsG.lp": example("flowshop/fsG.lp"), "fsI.lp": example("flowshop/fsI.lp") },
    ["0", "-c", "bound=16"],
  );
  assert.strictEqual(res.code, 30, res.output);
  assert.match(res.output, /Models +: 13\n/);

  // objectives that are not translated
  res = await run({ "encoding.lp": example("priorities/encoding.lp") }, ["--translate-opt=0"]);
  assert.strictEqual(res.code, 30, res.output);
  assert.match(res.output, /Cost: 14@2 3@1\nSATISFIABLE/);

  // nested terms need a large enough stack
  const nested = `${"(".repeat(400)}x${"+1)".repeat(400)}`;
  res = await run({ "nested.lp": `&dom { 0..3 } = x. &sum { ${nested} } <= 402.` }, ["0"]);
  assert.strictEqual(res.code, 30, res.output);
  assert.match(res.output, /Models +: 3\n/);

  // errors are reported
  res = await run({ "error.lp": "&sum { x*y } <= 1." }, []);
  assert.strictEqual(res.code, 65, res.output);
  assert.match(res.output, /ERROR: \(clingcon\): Invalid Syntax/);
};

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
