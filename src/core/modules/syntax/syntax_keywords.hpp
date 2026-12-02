#pragma once

#include <string_view>
#include <unordered_set>

namespace gf::core::syntax::detail
{
    inline const std::unordered_set<std::string_view> kCppKeywords = {
        "alignas", "alignof", "asm", "auto", "bool", "break", "case", "catch", "char",
        "char8_t", "char16_t", "char32_t", "class", "concept", "const", "consteval",
        "constexpr", "constinit", "const_cast", "continue", "co_await", "co_return",
        "co_yield", "decltype", "default", "delete", "do", "double", "dynamic_cast",
        "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend",
        "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept",
        "nullptr", "operator", "private", "protected", "public", "register", "reinterpret_cast",
        "requires", "return", "short", "signed", "sizeof", "static", "static_assert",
        "static_cast", "struct", "switch", "template", "this", "thread_local", "throw",
        "true", "try", "typedef", "typeid", "typename", "union", "unsigned", "using",
        "virtual", "void", "volatile", "wchar_t", "while"
    };

    inline const std::unordered_set<std::string_view> kCppBuiltinTypes = {
        "void", "bool", "char", "char8_t", "char16_t", "char32_t", "short", "int", "long",
        "float", "double", "signed", "unsigned", "wchar_t",
        "size_t", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t",
        "uint32_t", "uint64_t", "intptr_t", "uintptr_t", "ptrdiff_t", "string", "string_view",
        "vector", "map", "unordered_map", "set", "unordered_set", "array", "deque",
        "list", "pair", "tuple", "optional", "variant", "any", "unique_ptr", "shared_ptr",
        "weak_ptr", "function", "span"
    };

    inline const std::unordered_set<std::string_view> kJsTsKeywords = {
        "abstract", "any", "as", "asserts", "async", "await", "boolean", "break", "case",
        "catch", "class", "const", "constructor", "continue", "debugger", "declare",
        "default", "delete", "do", "else", "enum", "export", "extends", "false", "finally",
        "for", "from", "function", "get", "if", "implements", "import", "in", "infer",
        "instanceof", "interface", "is", "keyof", "let", "module", "namespace", "never",
        "new", "null", "number", "object", "of", "package", "private", "protected",
        "public", "readonly", "require", "return", "set", "static", "string", "super",
        "switch", "symbol", "this", "throw", "true", "try", "type", "typeof", "undefined",
        "unknown", "var", "void", "while", "with", "yield"
    };

    inline const std::unordered_set<std::string_view> kPythonKeywords = {
        "False", "None", "True", "and", "as", "assert", "async", "await", "break",
        "class", "continue", "def", "del", "elif", "else", "except", "finally", "for",
        "from", "global", "if", "import", "in", "is", "lambda", "nonlocal", "not", "or",
        "pass", "raise", "return", "try", "while", "with", "yield", "self", "cls"
    };

    inline const std::unordered_set<std::string_view> kRustKeywords = {
        "as", "async", "await", "break", "const", "continue", "crate", "dyn", "else",
        "enum", "extern", "false", "fn", "for", "if", "impl", "in", "let", "loop",
        "match", "mod", "move", "mut", "pub", "ref", "return", "self", "Self", "static",
        "struct", "super", "trait", "true", "type", "unsafe", "use", "where", "while"
    };

    inline const std::unordered_set<std::string_view> kRustBuiltinTypes = {
        "bool", "char", "i8", "i16", "i32", "i64", "i128", "isize", "u8", "u16",
        "u32", "u64", "u128", "usize", "f32", "f64", "str", "String", "Option",
        "Result", "Some", "None", "Ok", "Err", "Vec", "Box", "Rc", "Arc"
    };

    inline const std::unordered_set<std::string_view> kGoKeywords = {
        "break", "default", "func", "interface", "select", "case", "defer", "go",
        "map", "struct", "chan", "else", "goto", "package", "switch", "const",
        "fallthrough", "if", "range", "type", "continue", "for", "import", "return",
        "var", "true", "false", "nil", "iota"
    };

    inline const std::unordered_set<std::string_view> kGoBuiltinTypes = {
        "bool", "byte", "complex64", "complex128", "error", "float32", "float64",
        "int", "int8", "int16", "int32", "int64", "rune", "string", "uint",
        "uint8", "uint16", "uint32", "uint64", "uintptr", "any"
    };

    inline const std::unordered_set<std::string_view> kJavaCSharpKeywords = {
        "abstract", "assert", "boolean", "break", "byte", "case", "catch", "char",
        "class", "const", "continue", "default", "do", "double", "else", "enum",
        "extends", "final", "finally", "float", "for", "goto", "if", "implements",
        "import", "instanceof", "int", "interface", "long", "native", "new", "package",
        "private", "protected", "public", "return", "short", "static", "strictfp",
        "super", "switch", "synchronized", "this", "throw", "throws", "transient",
        "try", "void", "volatile", "while", "true", "false", "null",
        "async", "await", "decimal", "delegate", "event", "explicit", "extern", "fixed",
        "foreach", "implicit", "in", "internal", "is", "lock", "namespace", "object",
        "operator", "out", "override", "params", "readonly", "ref", "sbyte", "sealed",
        "sizeof", "stackalloc", "string", "struct", "typeof", "uint", "ulong", "unchecked",
        "unsafe", "ushort", "using", "virtual", "yield", "var", "record", "init"
    };

    inline const std::unordered_set<std::string_view> kQmlKeywords = {
        "import", "property", "signal", "function", "readonly", "required", "alias",
        "id", "var", "as", "default", "onClicked", "onPressed", "onReleased", "onChanged"
    };

    inline const std::unordered_set<std::string_view> kQmlElements = {
        "Item", "Rectangle", "Text", "Image", "Row", "Column", "RowLayout", "ColumnLayout",
        "GridLayout", "ListView", "GridView", "Repeater", "Button", "MouseArea", "DropArea",
        "ScrollView", "Flickable", "Menu", "MenuItem", "MenuSeparator", "Dialog", "Popup",
        "Timer", "Connections", "Binding", "Component", "Loader", "Window", "ApplicationWindow"
    };

    inline const std::unordered_set<std::string_view> kSqlKeywords = {
        "select", "from", "where", "insert", "into", "values", "update", "set", "delete",
        "create", "table", "drop", "alter", "join", "left", "right", "inner", "outer",
        "on", "group", "by", "order", "having", "limit", "offset", "and", "or", "not",
        "in", "is", "null", "primary", "key", "foreign", "references", "index", "unique",
        "constraint", "as", "distinct", "union", "all", "case", "when", "then", "else",
        "end", "like", "between", "exists", "count", "avg", "min", "max", "sum"
    };

    inline const std::unordered_set<std::string_view> kShellKeywords = {
        "if", "then", "else", "elif", "fi", "for", "in", "do", "done", "while", "until",
        "case", "esac", "function", "return", "exit", "echo", "export", "source", "local",
        "read", "set", "unset", "shift", "trap", "cd", "pwd", "mkdir", "rm", "cp", "mv"
    };

    inline const std::unordered_set<std::string_view> kCMakeKeywords = {
        "cmake_minimum_required", "project", "add_executable", "add_library",
        "target_link_libraries", "target_include_directories", "target_compile_definitions",
        "target_compile_options", "target_sources", "find_package", "find_path",
        "find_library", "find_program", "set", "unset", "option", "if", "else",
        "elseif", "endif", "foreach", "endforeach", "while", "endwhile", "function",
        "endfunction", "macro", "endmacro", "include", "return", "message"
    };
} // namespace gf::core::syntax::detail
