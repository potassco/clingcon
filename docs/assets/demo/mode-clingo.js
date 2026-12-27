ace.define(
  "ace/mode/clingo_highlight_rules",
  [
    "require",
    "exports",
    "module",
    "ace/lib/oop",
    "ace/mode/text_highlight_rules",
  ],
  function (require, exports, module) {
    "use strict";

    // Highlighting for the clingo 6 input language, ported from the pygments
    // lexer (https://github.com/rkaminsk/pygments_clingo); keep both in sync.
    //
    // #script (python) blocks use Ace's Python mode from mode-python.js,
    // which has to be loaded before this file.

    var oop = require("../lib/oop");
    var TextHighlightRules =
      require("./text_highlight_rules").TextHighlightRules;
    var PythonHighlightRules =
      require("./python_highlight_rules").PythonHighlightRules;

    var IDENTIFIER = "[_']*[a-z][A-Za-z0-9_']*";
    var VARIABLE = "[_']*[A-Z][A-Za-z0-9_']*";
    // characters theory operators are made of
    var THEORY_OP = "/!<=>+\\-*\\\\?&@|:;~^.";
    var ESCAPE = '\\\\(?:[ntr"\\\\]|u\\{[0-9A-Fa-f]{1,6}\\})';

    // Leaves the current state when nothing else matches.
    var popOtherwise = { token: "text", regex: "(?=\\S)", next: "pop" };

    var script = function (language, next) {
      return {
        token: [
          "keyword.control",
          "text",
          "paren.lparen",
          "text",
          "keyword.control",
          "text",
          "paren.rparen",
        ],
        regex: "(#script)(\\s*)(\\()(\\s*)(" + language + ")(\\s*)(\\))",
        next: next,
      };
    };

    var ClingoHighlightRules = function () {
      this.$rules = {
        start: [
          { include: "comments" },
          // statement modifiers following the final dot
          {
            token: [
              "paren.lparen",
              "text",
              "keyword.control",
              "text",
              "paren.rparen",
            ],
            regex:
              "(\\[)(\\s*)(default|override|true|false|free|release)(\\s*)(\\])",
          },
          script("python", "python-start"),
          script(IDENTIFIER, "script-other"),
          {
            token: ["keyword.control", "text", "string.quoted"],
            regex: "(#include)(\\s*)(<[^>\\n]*>)",
          },
          { token: "keyword.control", regex: "#theory\\b", push: "theory" },
          { token: "keyword.control", regex: "#sum\\+" },
          {
            token: "keyword.control",
            regex:
              "#(?:count|sum|min|max|sort|show|const|edge|minimize|minimise|" +
              "maximize|maximise|defined|heuristic|project|program|parts|" +
              "external|end|script|include)\\b",
          },
          {
            token: "constant.language",
            regex: "#(?:inf|infimum|sup|supremum|true|false)\\b",
          },
          { token: "keyword.control", regex: "#[A-Za-z0-9_]+" },
          { token: "keyword.operator", regex: "not\\b" },
          // theory atoms
          {
            token: "keyword.control",
            regex: "(?<![\\w')\\]])&" + IDENTIFIER,
          },
          { token: "punctuation.separator", regex: ":-|:~" },
          { token: "paren.lparen", regex: "[\\[({]" },
          { token: "paren.rparen", regex: "[\\])}]" },
          { include: "term" },
          { token: "punctuation.separator", regex: "[.,;:]" },
          { token: "invalid.illegal", regex: "\\S" },
        ],
        comments: [
          {
            token: ["comment.doc", "text", "entity.name.function"],
            regex: "(%\\*!)(\\s*)(" + IDENTIFIER + ")",
            push: "doc-params",
          },
          { token: "comment.block", regex: "%\\*", push: "nested-comment" },
          { token: "comment.line", regex: "%.*$" },
          { token: "comment.line", regex: "#!.*$" },
        ],
        term: [
          {
            token: "constant.numeric",
            regex:
              "0x[0-9A-Fa-f]+|0o[0-7]+|0b[01]+|[1-9][0-9]{0,2}(?:'[0-9]{3})+|\\d+",
          },
          { token: "string.quoted", regex: 'f"', push: "fstring" },
          { token: "string.quoted", regex: '"', push: "string" },
          {
            token: "constant.language",
            regex: "#(?:inf|infimum|sup|supremum)\\b",
          },
          { token: "variable.other", regex: VARIABLE },
          { token: "variable.language", regex: "_" },
          { token: "entity.name", regex: IDENTIFIER },
          { token: "keyword.operator", regex: "\\.\\." },
          {
            token: "keyword.operator",
            regex: "\\*\\*|<=|>=|!=|==|<>|[-+*/\\\\^?~&@|<>=!]",
          },
        ],
        string: [
          { token: "constant.language.escape", regex: ESCAPE },
          { token: "string.quoted", regex: '"', next: "pop" },
          { defaultToken: "string.quoted" },
        ],
        fstring: [
          {
            token: "constant.language.escape",
            regex: ESCAPE + "|\\{\\{|\\}\\}",
          },
          { token: "paren.lparen", regex: "\\{", push: "fstring-field" },
          { token: "string.quoted", regex: '"', next: "pop" },
          { defaultToken: "string.quoted" },
        ],
        "fstring-field": [
          { token: "paren.rparen", regex: "\\}", next: "pop" },
          { token: "support.function", regex: "![rs]?(?=[:}])" },
          { token: "support.function", regex: ':[^}"\\n]*(?=\\})' },
          {
            token: "entity.other.attribute-name",
            regex: "\\.[a-z][A-Za-z0-9_]*",
          },
          { token: "paren", regex: "\\[(?:0|[1-9][0-9]*)\\]" },
          { token: "paren", regex: "[()]" },
          { token: "punctuation.separator", regex: "[,;]" },
          { include: "term" },
          popOtherwise,
        ],
        theory: [
          { include: "comments" },
          { token: "keyword.control", regex: IDENTIFIER },
          { token: "paren.lparen", regex: "\\{", next: "theory-body" },
          popOtherwise,
        ],
        "theory-body": [
          { include: "comments" },
          { token: "paren.lparen", regex: "\\{", push: "theory-body" },
          { token: "paren.rparen", regex: "\\}", next: "pop" },
          {
            token: [
              "keyword.control",
              "keyword.control",
              "text",
              "punctuation.separator",
              "text",
              "constant.numeric",
            ],
            regex: "(&)(" + IDENTIFIER + ")(\\s*)(/)(\\s*)(\\d+)",
          },
          {
            token: "keyword.control",
            regex: "(?:unary|binary|left|right|head|body|any|directive)\\b",
          },
          { token: "support.type", regex: IDENTIFIER },
          { token: "constant.numeric", regex: "\\d+" },
          { token: "punctuation.separator", regex: ":(?![" + THEORY_OP + "])" },
          { token: "punctuation.separator", regex: "[,;]" },
          { token: "keyword.operator", regex: "[" + THEORY_OP + "]+" },
          { token: "invalid.illegal", regex: "\\S" },
        ],
        "nested-comment": [
          { token: "comment.block", regex: "\\*%", next: "pop" },
          { token: "comment.block", regex: "%\\*", push: "nested-comment" },
          { defaultToken: "comment.block" },
        ],
        // doc comments: %*! pred(X, Y) description Args: - X: ... *%
        "doc-params": [
          { token: "comment.doc", regex: "\\s+" },
          { token: "paren.lparen", regex: "\\(", next: "doc-vars" },
          { token: "comment.doc", regex: "(?=\\S)", next: "doc-body" },
        ],
        "doc-vars": [
          { token: "comment.doc", regex: "\\s+" },
          { token: "variable.parameter", regex: VARIABLE },
          { token: "punctuation.separator", regex: "," },
          { token: "paren.rparen", regex: "\\)", next: "doc-body" },
          { token: "comment.doc", regex: "(?=\\S)", next: "doc-body" },
        ],
        "doc-body": [
          { token: "comment.doc", regex: "\\*%", next: "pop" },
          { token: "comment.doc", regex: "%\\*", push: "nested-comment" },
          {
            token: ["comment.doc", "markup.heading"],
            regex: "^(\\s*)(Args:)",
            next: "doc-args",
          },
          { defaultToken: "comment.doc" },
        ],
        "doc-args": [
          { token: "comment.doc", regex: "\\*%", next: "pop" },
          { token: "comment.doc", regex: "%\\*", push: "nested-comment" },
          {
            token: [
              "comment.doc",
              "punctuation.separator",
              "comment.doc",
              "variable.parameter",
              "comment.doc",
              "punctuation.separator",
            ],
            regex: "^(\\s*)(-)(\\s*)(" + VARIABLE + ")(\\s*)(:)",
          },
          { defaultToken: "comment.doc" },
        ],
        "script-other": [
          { token: "keyword.control", regex: "#end\\s*\\.", next: "start" },
          { defaultToken: "string.quoted" },
        ],
      };

      var end = [
        { token: "keyword.control", regex: "#end\\s*\\.", next: "start" },
      ];
      this.embedRules(PythonHighlightRules, "python-", end);

      this.normalizeRules();

      this.metaData = {
        fileTypes: ["lp", "clingo"],
        name: "Clingo",
        scopeName: "source.clingo",
      };
    };

    oop.inherits(ClingoHighlightRules, TextHighlightRules);

    exports.ClingoHighlightRules = ClingoHighlightRules;
  },
);

ace.define(
  "ace/mode/clingo",
  [
    "require",
    "exports",
    "module",
    "ace/lib/oop",
    "ace/mode/text",
    "ace/mode/clingo_highlight_rules",
    "ace/mode/folding/cstyle",
  ],
  function (require, exports, module) {
    "use strict";

    var oop = require("../lib/oop");
    var TextMode = require("./text").Mode;
    var ClingoHighlightRules =
      require("./clingo_highlight_rules").ClingoHighlightRules;

    var Mode = function () {
      var PythonMode = require("ace/mode/python").Mode;
      this.HighlightRules = ClingoHighlightRules;
      this.createModeDelegates({ "python-": PythonMode });
    };
    oop.inherits(Mode, TextMode);

    (function () {
      this.lineCommentStart = "%";
      this.blockComment = { start: "%*", end: "*%" };
      this.$id = "ace/mode/clingo";
    }).call(Mode.prototype);

    exports.Mode = Mode;
  },
);
