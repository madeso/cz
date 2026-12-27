#pragma once

// Changes to the code that a editor can suggest

#include <optional>
#include <string>
#include <vector>

#include "cz/analysis.h"
#include "cz/workspace.h"


namespace cz
{

enum class ActionKind
{
    quick_fix, extract, inline_value, rewrite, organize_imports
};

struct Action
{
    ActionKind kind;
    std::string title;
    std::vector<TextEdit> edits;
    std::optional<std::size_t> fixes = {}; // index of the diagnostic
    std::optional<std::size_t> rename_at = {}; // a new name in the main file, after the edits
};

/// Everything that could be done with the selected code. What moves code around is only included if it doesn't lead to new errors.
std::vector<Action>
find_actions(Workspace* workspace, const std::string& file, const OffsetNoSource& selected);

}
