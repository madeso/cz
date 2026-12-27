#pragma once

#include <string>
#include <vector>

#include "cz/cpp_generator.h"
#include "cz/program.h"


namespace cz
{

enum class MarkdownFormat
{
    plain, // only markdown, can be read as it is
    hugo // with front matter and the shortcodes in data/hugo/layouts/shortcodes, so the site can decide what it looks like
};

/// A module to document, and where to find what it imports
struct DocumentedModule
{
    const Program* program;
    const Module* module;
};

/// Generate a page for each module, with everything that is exported from it, and a index page with the title.
/// The names in the documentation need to be checked with check_documentation.
std::vector<GeneratedFile>
generate_markdown(const std::vector<DocumentedModule>& modules, const std::string& title, MarkdownFormat format);

}
