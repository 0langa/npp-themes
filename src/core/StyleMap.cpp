#include "core/StyleMap.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <span>
#include <string>

namespace nppthemes {
namespace {

using enum Role;

struct Exact {
    std::string_view style;
    Role role;
};

struct LexerRules {
    std::string_view lexers; // space separated, with a space at both ends
    std::span<const Exact> rules;
};

// Names that mean something else in one language than in the others.
constexpr Exact markup[] = {{"DEFAULT", Text},  {"VALUE", String},  {"CDATA", String},
                            {"ENTITY", Escape}, {"XML START", Tag}, {"XML END", Tag}};
constexpr Exact css[] = {{"CLASS", Attribute},       {"ID", Function},
                         {"PSEUDOCLASS", Builtin},   {"UNKNOWN PSEUDOCLASS", Builtin},
                         {"PSEUDOELEMENT", Builtin}, {"LEGACY PSEUDOELEMENT", Builtin},
                         {"IDENTIFIER", Property},   {"UNKNOWN IDENTIFIER", Property},
                         {"VALUE", Constant},        {"IMPORTANT", Keyword},
                         {"DIRECTIVE", Keyword},     {"MEDIA", Keyword}};
constexpr Exact json[] = {{"KEYWORD", Constant}, {"LD KEYWORD", Keyword}, {"URI", Link}, {"COMPACT IRI", Link}};
constexpr Exact yaml[] = {
    {"IDENTIFIER", Property}, {"INSTRUCTION WORD", Constant}, {"TEXT", String}, {"DOCUMENT", Heading}};
constexpr Exact settings[] = {{"KEYWORD", Constant}, {"TABLE", Heading}, {"DEFVAL", Constant}};
constexpr Exact registry[] = {
    {"VALUE NAME", Property}, {"VALUE TYPE", Type}, {"ADDED KEY", Heading}, {"REMOVED KEY", Removed}};
constexpr Exact diff[] = {{"COMMAND", Function}, {"HEADER", Heading}, {"POSITION", Type}};
constexpr Exact markupText[] = {
    {"STRONG", Constant},   {"ULIST", Operator}, {"OLIST", Operator}, {"HRULE", Operator},   {"BLOCKQUOTE", Comment},
    {"STRIKEOUT", Comment}, {"CODE", String},    {"CODE2", String},   {"CODEBLOCK", String}, {"OPTION", Preprocessor}};
constexpr Exact latex[] = {{"COMMAND", Keyword},
                           {"SHORT COMMAND", Keyword},
                           {"SPECIAL CHAR", Escape},
                           {"SPECIAL", Escape},
                           {"MATH INLINE", Number},
                           {"MATH BLOCK", Number},
                           {"COMMAND OPTIONAL ARGUMENT", Attribute},
                           {"SYMBOL", Operator},
                           {"GROUP", Operator}};
constexpr Exact makefile[] = {{"IDENTIFIER", Variable}, {"TARGET", Function}};
constexpr Exact batch[] = {{"HIDE SYMBOL", Operator}, {"AFTER LABEL", Comment}};
constexpr Exact scripts[] = {{"SCALAR", Variable},       {"ARRAY", Variable},          {"HASH", Variable},
                             {"SYMBOL TABLE", Variable}, {"PROTOTYPE", Type},          {"FORMAT IDENTIFIER", Function},
                             {"FORMAT BODY", String},    {"DATA SECTION", Comment},    {"GLOBAL", Variable},
                             {"POD", DocComment},        {"POD VERBATIM", DocComment}, {"PARAM", Variable},
                             {"HERE DELIM", String}};
constexpr Exact php[] = {{"QUESTION MARK", Preprocessor},
                         {"WORD", Keyword},
                         {"PREDEFINED", Constant},
                         {"FUNCS AND METHODS 1", Builtin},
                         {"FUNCS AND METHODS 2", Builtin}};
constexpr Exact embeddedScript[] = {{"WORD", Text}, {"SYMBOLS", Operator}};
constexpr Exact cmake[] = {{"COMMAND", Function}, {"PARAMETER", Attribute}, {"USER DEFINED", Type}};
constexpr Exact smalltalk[] = {{"RETURN", Keyword},  {"KWS END", Function},
                               {"ASSIGN", Operator}, {"SPECIAL SELECTOR", Function},
                               {"BINARY", Operator}, {"GLOBAL", Type}};
constexpr Exact postscript[] = {{"Name", Variable},        {"LITERAL", Constant},    {"IMMEVAL", Builtin},
                                {"PAREN ARRAY", Operator}, {"PAREN DICT", Operator}, {"PAREN PROC", Operator},
                                {"TEXT", String}};
constexpr Exact sql[] = {{"Q OPERATOR", String}, {"GLOBAL", Variable}, {"SYSTEM TABLE", Type}};
constexpr Exact lisp[] = {{"SPECIAL", Operator}, {"FUNCTION WORD2", Builtin}};
constexpr Exact haskell[] = {{"CAPITAL", Type}, {"DATA", Type}, {"INSTANCE", Type}, {"IMPORT", Preprocessor}};
constexpr Exact raku[] = {{"POSITIONAL", Variable}, {"ASSOCIATIVE", Variable}, {"CALLABLE", Function}, {"MU", Type},
                          {"GRAMMAR", Type},        {"ADVERB", Attribute},     {"POD", DocComment}};
constexpr Exact hexRecords[] = {{"RECSTART", Keyword},      {"RECTYPE", Type},
                                {"NOADDRESS", Comment},     {"DATAADDRESS", Function},
                                {"STARTADDRESS", Function}, {"EXTENDEDADDRESS", Function},
                                {"BYTECOUNT", Number},      {"RECCOUNT", Number},
                                {"DATA_ODD", Text},         {"DATA_EVEN", Property},
                                {"DATA_UNKNOWN", Comment},  {"DATA_EMPTY", Comment},
                                {"CHECKSUM", Constant},     {"ADDRESSFIELD_UNKNOWN", Comment}};
constexpr Exact buildOutput[] = {{"DIFF Changed", Changed},
                                 {"DIFF Addition", Added},
                                 {"DIFF Deletion", Removed},
                                 {"DIFF Message", Heading},
                                 {"CMD Error", Function},
                                 {"VALUE Error", Text},
                                 {"GCC Included-From Error", Comment},
                                 {"GCC Excerpt Error", Comment},
                                 {"Escape Sequence", Comment},
                                 {"Unknown Escape Sequence", Comment}};

constexpr LexerRules lexerRules[] = {
    {" html xml ", markup},
    {" css ", css},
    {" json ", json},
    {" yaml ", yaml},
    {" ini props toml ", settings},
    {" registry ", registry},
    {" diff ", diff},
    {" txt2tags ", markupText},
    {" latex tex ", latex},
    {" makefile ", makefile},
    {" batch ", batch},
    {" perl ruby bash ", scripts},
    {" php ", php},
    {" javascript ", embeddedScript},
    {" cmake ", cmake},
    {" smalltalk ", smalltalk},
    {" postscript ", postscript},
    {" sql mssql ", sql},
    {" lisp scheme ", lisp},
    {" haskell ", haskell},
    {" raku ", raku},
    {" ihex srec tehex ", hexRecords},
    {" errorlist ", buildOutput},
};

class Name {
  public:
    explicit Name(std::string_view text) : text_(text) {
        std::transform(text_.begin(), text_.end(), text_.begin(),
                       [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
    }
    [[nodiscard]] bool has(std::initializer_list<std::string_view> parts) const {
        return std::any_of(parts.begin(), parts.end(),
                           [this](std::string_view part) { return text_.find(part) != std::string::npos; });
    }
    [[nodiscard]] bool starts(std::string_view part) const {
        return text_.starts_with(part);
    }
    /// `part` as a word of its own, so that "CHAR" does not match "CHARSET".
    [[nodiscard]] bool word(std::string_view part) const {
        for (auto at = text_.find(part); at != std::string::npos; at = text_.find(part, at + 1)) {
            const auto letter = [](char c) { return c >= 'A' && c <= 'Z'; };
            const bool before = at == 0 || !letter(text_[at - 1]);
            const auto end = at + part.size();
            const bool after = end >= text_.size() || !letter(text_[end]);
            if (before && after) {
                return true;
            }
        }
        return false;
    }
    [[nodiscard]] bool words(std::initializer_list<std::string_view> parts) const {
        return std::any_of(parts.begin(), parts.end(), [this](std::string_view part) { return word(part); });
    }
    [[nodiscard]] int trailingNumber() const {
        const auto digit = text_.find_last_not_of("0123456789");
        const auto from = digit == std::string::npos ? 0 : digit + 1;
        return from < text_.size() ? std::stoi(text_.substr(from, 3)) : 0;
    }

  private:
    std::string text_;
};

} // namespace

Role roleForStyle(std::string_view lexer, std::string_view style) {
    const std::string padded = " " + std::string(lexer) + " ";
    for (const auto& entry : lexerRules) {
        if (entry.lexers.find(padded) == std::string_view::npos) {
            continue;
        }
        for (const auto& rule : entry.rules) {
            if (rule.style == style) {
                return rule.role;
            }
        }
    }

    const Name name(style);

    // The user's own keyword lists get different colors, so that they can be told apart.
    if (name.starts("USER KEYWORDS") || name.starts("KEYWORDS ") || name.starts("KEYWORD ")) {
        constexpr std::array cycle{Keyword, Type, Function, Constant, Builtin, Property, Variable, Label};
        const int number = name.trailingNumber();
        if (number > 0) {
            const bool own = name.starts("USER");
            return cycle[static_cast<std::size_t>(own ? number : number - 1) % cycle.size()];
        }
    }

    if (name.starts("OPERATOR")) {
        return Operator;
    }
    if (name.starts("PREDEFINED ")) {
        return name.has({"VARIABLE"}) ? Variable : name.has({"ATTRIBUTE"}) ? Attribute : Constant;
    }
    if (name.has({"REGEX COMMENT"})) {
        return Comment;
    }
    if (name.has({"COMMENT", "DSC "}) || name.has({"DOC AND"})) {
        if (name.has({"DOC KEYWORD", "DOCUMENTATION", "COMMENT KEY"})) {
            return DocTag;
        }
        if (name.has({"DOC", "DSC", "FUNCTION COMMENT", "MODULE COMMENT"}) && !name.has({"PREPROCESSOR"})) {
            return DocComment;
        }
        return Comment;
    }
    if (name.has({"TAG UNKNOWN"}) || name.starts("USER TAGS")) {
        return Tag;
    }
    if (name.has({"ATTRIBUTE UNKNOWN"}) || name.starts("USER ATTRIBUTES")) {
        return Attribute;
    }
    if (name.has({"ERROR", "ILLEGAL", "GARBAGE", "WRONG", "UNKNOWN", "BAD ", "TOO MANY", "NOT CLOSED", "IDEOL",
                  "INFIXEOL", "STRING EOL", "VERBATIM EOL"})) {
        return Error;
    }
    if (name.has({"VAR IN", "STRING VAR", "REGEX VAR"})) {
        return Variable;
    }
    if (name.has({"ESCAPE"}) || name.has({"VERBATIM SPECIAL"})) {
        return Escape;
    }
    if (name.has({"REGEX", "STRING QR", "TRANSLATION"})) {
        return Regex;
    }
    if (name.has({"SGML"})) {
        return name.has({"STRING"}) ? String : Preprocessor;
    }
    if (name.has(
            {"STRING", "CHARACTER", "QUOTE", "VERBATIM", "TRIPLE", "HEREDOC", "HERE Q", "TEMPLATE LIT", "BACKTICK"}) ||
        name.word("CHAR")) {
        return String;
    }
    if (name.has({"NUMBER", "NUMERIC", "HEX DIGIT", "LINENUM", "DATE", "MONEY", "TUPLE", "PAIR ("}) ||
        name.words({"TIME", "BINARY"})) {
        return Number;
    }
    if (name.has({"PREPROC", "DIRECTIVE", "MACRO", "PRAGMA", "ANNOTATION", "DECORATOR", "DEFINE", "MODULE ATTRIBUTES",
                  "ASP SYMBOL", "SCRIPT TYPE", "POSTPROC"}) &&
        !name.has({"MACRODEF", "TABLE", "USER DEFINE", "OPERAND"})) {
        return Preprocessor;
    }
    if (name.has({"WHILEDEF", "FOREACHDEF", "IFDEF", "MACRODEF"})) {
        return Keyword;
    }
    if (name.words({"HEADER", "SECTION", "SECTIONS", "SUBSECTION", "PREFACE"}) ||
        name.words({"H1", "H2", "H3", "H4", "H5", "H6"})) {
        return Heading;
    }
    if (name.words({"TAG", "TAGNAME"})) {
        return Tag;
    }
    if (name.words({"URL", "EMAIL", "LINK", "FILE"})) {
        return Link;
    }
    if (name.has({"CONSTANT", "LITERAL"}) ||
        name.words({"BOOL", "NIL", "SELF", "SUPER", "ATOM", "SYMBOL", "ISSUE", "GUID", "ENUM", "NODEPATH"})) {
        return Constant;
    }
    if (name.words({"LABEL", "TARGET", "NODE NAME", "REFERENCE", "LIFETIME", "LOCALE", "EXPAND"})) {
        return Label;
    }
    if (name.has({"BUILT-IN", "BUILTIN", "BUILIN", "CMDLET", "ALIAS", "CORE API", "PLUGIN", "PREDECLARED", "FILTER",
                  "STORED PROC", "STD FUNCTION", "DLL FUNCTION"})) {
        return Builtin;
    }
    if (name.has({"VARIABLE", "SCALAR", "PARAMETER", "INSTANCE VAR", "CLASS VAR"}) ||
        name.words({"VAR", "GLOBAL", "PARAM", "REGISTER", "ANONYMOUS"})) {
        return Variable;
    }
    if (name.has({"FUNCTION", "METHOD", "DEF NAME", "FUNC"}) || name.words({"COMMAND", "COMOBJ", "SENT", "DEFWORDS"})) {
        return Function;
    }
    if (name.has({"TYPE", "CLASS", "MODULE", "RECORD", "PACKAGE", "OBJECT DEF", "DOMAIN DEF", "TABLE DEF"})) {
        return Type;
    }
    if (name.has({"PROPERTY", "PROPERTIES", "COL NAME", "DESCRIPTORS"}) || name.words({"KEY", "TABLE SQL"})) {
        return Property;
    }
    if (name.has({"ATTRIBUTE"}) || name.words({"MODIFIER", "QUALIFIER"})) {
        return Attribute;
    }
    if (name.has({"OPERATOR", "ASSIGNMENT", "DELIMITER", "BRACE", "SYMBOLS", "INFIX", "ASTERISK", "CONTINUATION",
                  "SUBSTITUTION"})) {
        return Operator;
    }
    if (name.has({"KEYWORD2", "KEYWORDS2", "WORD2", "PREWORD2"})) {
        return Type;
    }
    if (name.has({"KEYWORD3", "KEYWORDS3", "USER2"})) {
        return Function;
    }
    if (name.has({"KEYWORD4", "KEYWORD5", "KEYWORD6", "USER3", "USER4", "KEYWORD (DATATYPES)"})) {
        return Constant;
    }
    if (name.has({"INSTRUCTION WORD", "KEYWORD", "KEYWORDS", "RESERVED", "STATEMENT", "INSTRUCTION", "OPCODE",
                  "PREWORD", "DECLARATION", "CONTROL", "IMPORTANT", "TASK START", "PAGE EX", "MODIFICATORS"}) ||
        name.words({"WORD", "INSTR", "EVENT", "ASM", "MAJOR"})) {
        return Keyword;
    }
    if (name.words({"USER1", "USER", "USER DEFINED", "USER DEFINE", "SPECIAL", "MINOR"})) {
        return Type;
    }
    if (name.words({"DELETED"})) {
        return Removed;
    }
    if (name.words({"ADDED"})) {
        return Added;
    }
    return Text;
}

} // namespace nppthemes
