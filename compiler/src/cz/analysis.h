#pragma once

// What a editor needs to know about a program: where things are declared and used, and what types they have

#include <compare>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "cz/checker.h"
#include "cz/errorhandler.h"
#include "cz/listener.h"
#include "cz/modules.h"
#include "cz/token.h"


namespace cz
{

/// The start of something in a file
struct Place
{
    std::string file;
    std::size_t offset;

    auto operator<=>(const Place&) const = default;
};

struct PlaceRange
{
    std::string file;
    OffsetNoSource range;
};

enum class NameKind
{
    structure, interface, onion, enumeration, alias, trait, constant, function, overload, method, macro,
    field, variant, enum_value, hint_variable, parameter, type_parameter, variable,
    module // the name in `#all : name`
};

struct DeclaredName
{
    NameKind kind;
    std::string name;
    Place place; // of the name
    OffsetNoSource range; // everything that belongs to it, but not the documentation
    std::string container; // the type or function that it is in, or empty
    bool is_exported = false;
    std::string code; // how it is declared
    std::string documentation = {}; // markdown
    const FunctionDeclaration* function = nullptr; // only for functions and methods
    std::optional<PlaceRange> type = {}; // where the type is written, if it is
};

/// Which names are the same thing. Several programs can be added to the same graph.
struct NameGraph
{
    std::map<Place, std::string> names; // everything that is in any of the others
    std::map<Place, std::set<Place>> declarations; // from where a name is used, it could be more than one in generic code
    std::map<Place, std::set<Place>> implements; // from functions in a struct to the ones in traits

    void
    add(const NameGraph& other);

    /// Where the name at the place is declared, or the place itself if it is a declaration. Goes past places that only pass on the
    /// name, like the variables that a function captures.
    std::set<Place>
    find_declarations(const Place& place) const;

    /// All places where something with one of the declarations is used, without the declarations.
    std::set<Place>
    find_uses(const std::set<Place>& declared) const;

    /// All names that have to change if the one at the place does
    std::set<Place>
    find_same(const Place& place) const;
};

struct Diagnostic
{
    PlaceRange where;
    bool is_error;
    std::string message;

    struct Note
    {
        PlaceRange where;
        std::string message;
    };
    std::vector<Note> notes;
};

struct ValueType
{
    OffsetNoSource range;
    Type type;
};

/// A statement that is in a block, so there can be other statements before and after it
struct StatementRange
{
    OffsetNoSource range;
    StatementType type;
    std::size_t block; // the same for all statements in a block
};

struct AnalyzedFile
{
    std::shared_ptr<Source> source;
    std::vector<Token> tokens; // ends with a EOF
    const Module* module;

    /// The last token that starts before or at the offset, also if the offset is after it. Null if there is none.
    const Token*
    find_token(std::size_t offset) const;

    /// The name that the offset is in or directly after, or null
    const Token*
    find_name(std::size_t offset) const;
};

struct Analysis
{
    std::string main_file;
    std::map<std::string, AnalyzedFile> files; // the main file and everything it imports, by name
    std::vector<Diagnostic> diagnostics; // in all files
    NameGraph graph;
    std::map<Place, DeclaredName> declared;
    std::map<Place, std::string> imported_files; // from the name of a module in a import
    std::map<Place, std::shared_ptr<const EmbeddedFile>> embedded_files; // from the path in a #embed

    // only for the main file
    std::vector<ValueType> values;
    std::vector<std::pair<OffsetNoSource, Type>> expected; // for `.Name`
    std::vector<std::pair<std::size_t, std::vector<const FunctionDeclaration*>>> calls; // from the name of the function
    std::vector<UnknownName> unknown;
    std::map<std::size_t, StatementRange> statements; // from where they start

    std::map<std::size_t, std::vector<Type>> variables; // from where they are declared, a variable in generic code can have several types

    // the others point to things in these
    struct Run
    {
        Program program;
        CheckedProgram checked;
    };
    std::vector<std::unique_ptr<Run>> runs;

    const AnalyzedFile& main() const { return files.at(main_file); }
    const Program& program() const { return runs[0]->program; }

    /// null if there is none
    const DeclaredName*
    find_declared(const Place& place) const;

    /// Everything in a import in the main file, and what it is called there. For `#all : name` that is without `name.`
    std::vector<std::pair<std::string, const DeclaredName*>>
    find_imported(const ImportDeclaration& import) const;
};

/// The path in the form that is used everywhere here
std::string
normalize_path(const std::filesystem::path& path);

/// Load and check a file, and everything it imports. This never fails, but with errors there are things that aren't known. The code
/// in examples is included.
std::unique_ptr<Analysis>
analyze(const std::string& file, std::string source, const std::filesystem::path& std_dir, const FileReader& read_file, const ImportSearch& search = {});

bool
is_name(const std::string& name);

bool
is_opening(TokenType type);

bool
is_closing(TokenType type);

}
