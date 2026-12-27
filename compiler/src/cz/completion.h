#pragma once

// What a editor shows while writing code: what could be written next, the arguments of a call and what a name is

#include <optional>
#include <string>
#include <vector>

#include "cz/analysis.h"
#include "cz/workspace.h"


namespace cz
{

enum class CompletionKind
{
    name, // see name_kind
    keyword, module, type, argument
};

struct Completion
{
    CompletionKind kind;
    std::optional<NameKind> name_kind;
    std::string label;
    std::string text; // to insert, in a snippet `$1` is where to continue writing
    bool is_snippet = false;
    std::string detail; // how it is declared
    std::string documentation; // markdown
    std::vector<TextEdit> edits = {}; // also needed, to import it
    std::string from_module = {}; // that it isn't imported from yet
};

struct CompletionList
{
    OffsetNoSource replaced; // what is written so far, it isn't used to filter the list
    std::vector<Completion> items;
};

/// What could be written at the offset
CompletionList
complete(Workspace* workspace, const std::string& file, std::size_t offset);

struct Signature
{
    std::string label;
    std::string documentation; // markdown

    struct Parameter
    {
        OffsetNoSource range; // in the label
        std::string documentation;
    };
    std::vector<Parameter> parameters;
};

struct SignatureHelp
{
    std::vector<Signature> signatures;
    std::size_t active_signature;
    std::size_t active_parameter;
};

/// The functions in the call that the offset is in, or nullopt if it isn't in one
std::optional<SignatureHelp>
find_signatures(Workspace* workspace, const std::string& file, std::size_t offset);

struct Hover
{
    OffsetNoSource range;
    std::string text; // markdown
};

std::optional<Hover>
find_hover(const Analysis& analysis, std::size_t offset);

/// The type of a variable or parameter in the main file, or empty if it isn't known
std::string
find_variable_type(const Analysis& analysis, std::size_t declaration);

}
