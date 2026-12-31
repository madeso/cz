#pragma once

// The language server protocol: https://microsoft.github.io/language-server-protocol/

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "cz/json.h"
#include "cz/source.h"
#include "cz/workspace.h"


namespace cz
{

/// The protocol counts lines from 0, and characters in UTF-16
struct Position
{
    std::size_t line;
    std::size_t character;

    bool operator==(const Position&) const = default;
};

Position
position_from_offset(std::string_view source, std::size_t offset);

/// The end of the line or file if there is no such position
std::size_t
offset_from_position(std::string_view source, const Position& position);

/// Returns nullopt if it isn't a file
std::optional<std::filesystem::path>
path_from_uri(std::string_view uri);

/// The same, as the name that is used for files with code
std::optional<std::string>
file_from_uri(std::string_view uri);

std::string
uri_from_file(std::string_view file);

/// Handles messages from a editor, one at a time. How they are sent is up to the caller.
struct LanguageServer
{
    LanguageServer(std::filesystem::path std_dir, FileReader read_file, FileLister list_files);

    /// Returns the answers, a notification has none
    std::vector<Json>
    handle(const Json& message);

    /// The errors and warnings in the open files, for the ones where they have changed. This can take some time, so it is best to wait
    /// until there are no more messages.
    std::vector<Json>
    find_diagnostics();

    /// Set when the editor asks the server to exit
    std::optional<int> exit_code;

private:
    Workspace workspace;
    std::map<std::string, std::string> uris; // of the open files, as the editor writes them
    std::map<std::string, std::string> published; // the last diagnostics
    bool is_shut_down = false;
    bool has_rename_command = false;

    /// Returns nullopt if there is no such request
    std::optional<Json> find_answer(const std::string& method, const Json& parameters);
    void handle_notification(const std::string& method, const Json& parameters);

    std::string find_uri(const std::string& file) const;
    std::string find_source(const Analysis* analysis, const std::string& file) const;
    Json make_range(std::string_view source, const OffsetNoSource& range) const;
    Json make_location(const Analysis* analysis, const Place& place) const;
    Json make_locations(const Analysis* analysis, const std::set<Place>& places) const;
    Json make_workspace_edit(const std::vector<TextEdit>& edits) const;
    Json make_diagnostic(const Analysis& analysis, const Diagnostic& diagnostic) const;

    Json initialize(const Json& parameters);
    Json complete(const std::string& file, std::size_t offset);
    Json find_signature_help(const std::string& file, std::size_t offset);
    Json find_references(const std::string& file, std::size_t offset, bool include_declaration);
    Json find_highlights(const Analysis& analysis, std::size_t offset) const;
    Json find_implementations(const std::string& file, std::size_t offset);
    Json find_type_definition(const Analysis& analysis, std::size_t offset) const;
    Json find_document_symbols(const Analysis& analysis) const;
    Json find_workspace_symbols(const std::string& query);
    Json find_folding(const Analysis& analysis) const;
    Json find_selection(const Analysis& analysis, std::size_t offset) const;
    Json find_semantic_tokens(const Analysis& analysis) const;
    Json find_inlay_hints(const Analysis& analysis, const OffsetNoSource& range) const;
    Json find_code_actions(const std::string& file, const OffsetNoSource& range, const Json& only);
};

}
