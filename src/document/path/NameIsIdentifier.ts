// Utilities for determining if a string is a valid identifier for codegen purposes.

// This list of reserved words includes the literals "true", "false", "null", also invalid identifiers.
const JAVA_KEYWORDS = [
  "abstract",
  "continue",
  "for",
  "new",
  "switch",
  "assert",
  "default",
  "goto",
  "package",
  "synchronized",
  "boolean",
  "do",
  "if",
  "private",
  "this",
  "break",
  "double",
  "implements",
  "protected",
  "throw",
  "byte",
  "else",
  "import",
  "public",
  "throws",
  "case",
  "enum",
  "instanceof",
  "return",
  "transient",
  "catch",
  "extends",
  "int",
  "short",
  "try",
  "char",
  "final",
  "interface",
  "static",
  "void",
  "class",
  "finally",
  "long",
  "strictfp",
  "volatile",
  "const*",
  "float",
  "native",
  "super",
  "while",
  "true",
  "false",
  "null"
];

const PYTHON_KEYWORDS = [
  "False",
  "class",
  "from",
  "or",
  "None",
  "continue",
  "global",
  "pass",
  "True",
  "def",
  "if",
  "raise",
  "and",
  "del",
  "import",
  "return",
  "as",
  "elif",
  "in",
  "try",
  "assert",
  "else",
  "is",
  "while",
  "async",
  "except",
  "lambda",
  "with",
  "await",
  "finally",
  "nonlocal",
  "yield",
  "break",
  "for",
  "not"
];

type NameIssues = {
  Empty: { kind: "Empty" };
  InvalidStartCharacter: { kind: "InvalidStartCharacter"; name: string };
  InvalidCharacter: {
    kind: "InvalidCharacter";
    name: string;
    character: string[];
  };
  IsJavaKeyword: { kind: "IsJavaKeyword"; name: string };
  IsPythonKeyword: { kind: "IsPythonKeyword"; name: string };
};
type NameIssueKind = keyof NameIssues;
type NameIssue = NameIssues[NameIssueKind] & {
  uiMessage: string;
};
function internalIsIdentifier(
  name: string
): NameIssues[NameIssueKind] | undefined {
  if (name.length === 0) {
    return { kind: "Empty" };
  }

  if (name.at(0)?.match("[0-9_]")) {
    return { kind: "InvalidStartCharacter", name };
  }
  // Get a deduplicated list of invalid characters.
  // deduplication for string arrays in https://stackoverflow.com/a/9229821
  const alreadyFlaggedCharacters: Record<string, boolean> = {};
  const invalidCharacters = name
    .match(RegExp("[^A-Za-z0-9_]", "g"))
    ?.filter(function (item) {
      return alreadyFlaggedCharacters[item] !== undefined
        ? false
        : (alreadyFlaggedCharacters[item] = true);
    });
  if (invalidCharacters != null && invalidCharacters.length > 0) {
    return { kind: "InvalidCharacter", name, character: invalidCharacters };
  }
  if (JAVA_KEYWORDS.includes(name)) {
    return { kind: "IsJavaKeyword", name };
  }
  if (PYTHON_KEYWORDS.includes(name)) {
    return { kind: "IsPythonKeyword", name };
  }
}
function issueMessage(problem: NameIssues[NameIssueKind]): string {
  switch (problem.kind) {
    case "Empty":
      return "Empty";
    case "InvalidStartCharacter":
      return "Must start with letter";
    case "InvalidCharacter":
      return `Can only use letters, 0-9, and _. Can't use ${problem.character.map((c) => `${c.replace(" ", "[space]")}`).join(" ")}`;
    case "IsJavaKeyword":
      return "Can't be Java keyword";
    case "IsPythonKeyword":
      return "Can't be Python keyword";
  }
}
export function isValidIdentifier(name: string): NameIssue | undefined {
  const problem = internalIsIdentifier(name);
  if (problem === undefined) {
    return undefined;
  }
  return { ...problem, uiMessage: issueMessage(problem) };
}
