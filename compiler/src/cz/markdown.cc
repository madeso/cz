#include "cz/markdown.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <string_view>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/cpp_names.h"
#include "cz/documentation.h"
#include "cz/errorhandler.h"
#include "cz/scanner.h"
#include "cz/source_code.h"


namespace cz { namespace {


/// The name of the file, without the extension
std::string
page_name(const Module& module)
{
    return cpp_module_name(module.short_name());
}


struct IgnoreErrors : ErrorHandler
{
    void on_errors(const Offset&, const std::vector<std::string>&) override {}
    void on_warnings(const Offset&, const std::vector<std::string>&) override {}
    void on_notes(const Offset&, const std::vector<std::string>&) override {}
};


// --------------------------------------------------------------------------------------------
// pages

/// The names that are shown for a parameter: first the one in a call, and then the one in the function if it isn't the same.
struct ParameterText
{
    std::string argument_name;
    std::string name;
    std::string text;
};


struct MemberText
{
    std::string code;
    std::string text;
};


/// Something with its own headline
struct Item
{
    std::string id; // that links use, unique on the page
    std::string title;
    std::string name; // as it is declared
    std::string code;
    const Documentation* documentation; // null if there is none
    std::vector<ParameterText> parameters;
    std::string member_title;
    std::vector<MemberText> members; // fields, variants or enum values, only the ones that are documented
    std::vector<Item> functions; // in a type
    std::string type_name; // that it is in, or is
};


struct Section
{
    std::string title;
    std::vector<Item> items;
};


struct Page
{
    const Program* program;
    const Module* module;
    std::vector<Section> sections;
    std::map<std::pair<std::string, std::string>, std::string> ids; // from type (or empty) and name, if there are several it is the first
};


/// The first sentence
std::string
find_brief(const Documentation* documentation)
{
    if(documentation == nullptr) { return ""; }
    const auto& text = documentation->text;
    auto ret = text.substr(0, text.find("\n\n"));
    std::replace(ret.begin(), ret.end(), '\n', ' ');
    const auto end = ret.find(". ");
    return end == std::string::npos ? ret : ret.substr(0, end + 1);
}


/// The id that both GitHub and Hugo give to a headline, so it works as a link in plain markdown too
std::string
make_id(std::map<std::string, std::size_t>* used, const std::string& name)
{
    std::string ret;
    for(const char c: name)
    {
        const auto is_upper = 'A' <= c && c <= 'Z';
        const auto is_used = is_upper || ('a' <= c && c <= 'z') || ('0' <= c && c <= '9') || c == '_';
        if(c == ' ') { ret += '-'; }
        if(is_used) { ret += is_upper ? static_cast<char>(c - 'A' + 'a') : c; }
    }
    const auto count = (*used)[ret]++;
    return count == 0 ? ret : fmt::format("{}-{}", ret, count);
}


struct PageMaker
{
    Page page;
    std::map<std::string, std::size_t> used_ids;

    explicit PageMaker(const DocumentedModule& x)
        : page{x.program, x.module, {}, {}}
    {
        // the headline of the page, and of the sections
        make_id(&used_ids, x.module->short_name());
        const auto& module = *x.module;
        add("Types", module.structs, [this](const StructDeclaration& s) { return make_struct(s); });
        add("Types", module.unions, [this](const UnionDeclaration& u) { return make_union(u); });
        add("Types", module.enums, [this](const EnumDeclaration& e) { return make_enum(e); });
        add("Types", module.typedefs, [this](const TypedefDeclaration& t) { return make_item("", t.name, typedef_to_source(t), t.documentation, find_parameters(t.type_parameters, t.documentation.get())); });
        add("Traits", module.traits, [this](const TraitDeclaration& t)
        {
            auto ret = make_item("", t.name, "trait " + t.name + type_parameters_to_source(t.type_parameters), t.documentation, find_parameters(t.type_parameters, t.documentation.get()));
            add_functions(&ret, t.functions);
            return ret;
        });
        add("Functions", module.functions, [&](const FunctionDeclaration& f) { return make_function("", f, module.functions); });
        add("Functions", module.overloads, [&](const OverloadDeclaration& o) { return make_item("", o.name, overload_to_source(o, module.functions), o.documentation, {}); });
        std::vector<ConstDeclaration> consts;
        std::copy_if(module.consts.begin(), module.consts.end(), std::back_inserter(consts), [](const ConstDeclaration& c) { return c.is_exported; });
        add("Consts", consts, [this](const ConstDeclaration& c) { return make_item("", c.variable->name, const_to_source(c), c.documentation, {}); });
        std::vector<MacroDeclaration> macros;
        for(const auto& m: module.macros) { macros.emplace_back(*m); }
        add("Macros", macros, [this](const MacroDeclaration& m)
        {
            std::vector<ParameterText> parameters;
            for(const auto& parameter: m.parameters)
            {
                add_parameter(&parameters, parameter.name, parameter.name, m.documentation.get());
                for(const auto& body: parameter.bodies) { add_parameter(&parameters, body.name, body.name, m.documentation.get()); }
            }
            return make_item("", m.name, macro_to_source(m), m.documentation, std::move(parameters));
        });
    }

    template<typename T, typename Make>
    void
    add(const std::string& title, const std::vector<T>& declarations, const Make& make)
    {
        for(const auto& x: declarations)
        {
            if(x.is_exported == false) { continue; }
            if(page.sections.empty() || page.sections.back().title != title)
            {
                make_id(&used_ids, title);
                page.sections.emplace_back(Section{title, {}});
            }
            page.sections.back().items.emplace_back(make(x));
        }
    }

    static void
    add_parameter(std::vector<ParameterText>* parameters, const std::string& argument_name, const std::string& name, const Documentation* documentation)
    {
        if(documentation == nullptr) { return; }
        for(const auto& x: documentation->parameters)
        {
            if(x.name == name) { parameters->emplace_back(ParameterText{argument_name, name, x.text}); }
        }
    }

    static std::vector<ParameterText>
    find_parameters(const std::vector<TypeParameter>& parameters, const Documentation* documentation)
    {
        std::vector<ParameterText> ret;
        for(const auto& x: parameters) { add_parameter(&ret, x.name, x.name, documentation); }
        return ret;
    }

    Item
    make_item
    (
        const std::string& type_name, const std::string& name, std::string code, const std::shared_ptr<const Documentation>& documentation, std::vector<ParameterText> parameters,
        const std::string& arguments = ""
    )
    {
        const auto full_name = (type_name.empty() ? name : type_name + "." + name) + arguments;
        auto id = make_id(&used_ids, full_name);
        page.ids.insert({{type_name, name}, id});
        return Item{std::move(id), full_name, name, std::move(code), documentation.get(), std::move(parameters), "", {}, {}, type_name.empty() ? name : type_name};
    }

    /// Functions with the same name also have the names of the arguments in the title
    Item
    make_function(const std::string& type_name, const FunctionDeclaration& x, const std::vector<FunctionDeclaration>& all)
    {
        const auto same_name = std::count_if(all.begin(), all.end(), [&x](const FunctionDeclaration& other) { return other.name == x.name; });

        auto parameters = find_parameters(x.type_parameters, x.documentation.get());
        for(const auto& parameter: x.parameters)
        {
            const auto is_first = &parameter == &x.parameters.front();
            add_parameter(&parameters, parameter.argument_name.empty() && is_first ? parameter.name : parameter.argument_name, parameter.name, x.documentation.get());
        }
        return make_item(type_name, x.name, function_to_source(x), x.documentation, std::move(parameters), same_name > 1 ? signature_to_string(x).substr(x.name.size()) : "");
    }

    void
    add_functions(Item* item, const std::vector<FunctionDeclaration>& functions)
    {
        for(const auto& x: functions) { item->functions.emplace_back(make_function(item->name, x, functions)); }
    }

    void
    add_member(Item* item, const std::string& name, const std::string& code, const std::shared_ptr<const Documentation>& documentation)
    {
        // links to a member go to the type
        page.ids.insert({{item->name, name}, item->id});
        if(documentation != nullptr) { item->members.emplace_back(MemberText{code, documentation->text}); }
    }

    Item
    make_struct(const StructDeclaration& x)
    {
        auto ret = make_item("", x.name, struct_to_source(x), x.documentation, find_parameters(x.type_parameters, x.documentation.get()));
        ret.member_title = "Fields";
        for(const auto& field: x.fields) { add_member(&ret, field.name, field_to_source(field), field.documentation); }
        add_functions(&ret, x.functions);
        return ret;
    }

    Item
    make_union(const UnionDeclaration& x)
    {
        auto ret = make_item("", x.name, union_to_source(x), x.documentation, find_parameters(x.type_parameters, x.documentation.get()));
        ret.member_title = "Variants";
        for(const auto& variant: x.variants)
        {
            add_member(&ret, variant.name, variant_to_source(variant), variant.documentation);
            if(variant.fields.has_value() == false) { continue; }
            for(const auto& field: *variant.fields)
            {
                if(field.documentation != nullptr)
                {
                    ret.members.emplace_back(MemberText{fmt::format("{}.{}", variant.name, field_to_source(field)), field.documentation->text});
                }
            }
        }
        return ret;
    }

    Item
    make_enum(const EnumDeclaration& x)
    {
        auto ret = make_item("", x.name, enum_to_source(x), x.documentation, {});
        ret.member_title = "Values";
        for(const auto& value: x.values) { add_member(&ret, value.name, value.name, value.documentation); }
        return ret;
    }
};


struct Writer
{
    const std::vector<Page>& pages;
    std::string title;
    std::string text = {};

    explicit Writer(const std::vector<Page>& p, std::string t)
        : pages(p)
        , title(std::move(t))
    {
    }

    virtual ~Writer() = default;

    virtual std::string write_page(const Page& page) = 0;
    virtual std::string write_index() = 0;

    void
    line(std::string_view content = "")
    {
        text += content;
        text += '\n';
    }

    struct Target
    {
        const Page* page;
        std::string id;
    };

    /// Returns nullopt if there is nothing to link to, like for something that isn't exported
    std::optional<Target>
    find_target(const Page& from, std::string_view type_name, const std::string& name) const
    {
        const auto found = find_documented(*from.program, *from.module, type_name, name);
        if(found.has_value() == false) { return std::nullopt; }
        // the same file is loaded several times if several of the modules import it
        const auto page = std::find_if(pages.begin(), pages.end(), [&found](const Page& x) { return x.module->source->filename == found->module->source->filename; });
        if(page == pages.end()) { return std::nullopt; }
        const auto id = page->ids.find(found->member.empty() ? std::pair{std::string{}, found->name} : std::pair{found->name, found->member});
        return id != page->ids.end() ? std::optional{Target{&*page, id->second}} : std::nullopt;
    }
};


// --------------------------------------------------------------------------------------------
// plain markdown

struct PlainWriter : Writer
{
    using Writer::Writer;

    static std::string
    link_to(const Page& from, const Target& target)
    {
        return fmt::format("{}#{}", target.page == &from ? "" : page_name(*target.page->module) + ".md", target.id);
    }

    /// Text in a table has to be on a single line
    static std::string
    in_table(const std::string& markdown)
    {
        std::string ret;
        for(std::size_t index = 0; index < markdown.size(); index += 1)
        {
            const auto c = markdown[index];
            if(c == '|') { ret += "\\|"; }
            else if(c != '\n') { ret += c; }
            else if(index + 1 < markdown.size() && markdown[index + 1] == '\n')
            {
                ret += "<br><br>";
                index += 1;
            }
            else { ret += ' '; }
        }
        return ret;
    }

    void
    paragraph(const std::string& markdown)
    {
        if(markdown.empty()) { return; }
        line(markdown);
        line();
    }

    /// The code could have ``` in it
    void
    code_block(const std::string& code)
    {
        std::string fence = "```";
        while(code.find(fence) != std::string::npos) { fence += '`'; }
        line(fence + "c");
        line(code);
        line(fence);
        line();
    }

    void
    table(const std::string& first, const std::vector<std::pair<std::string, std::string>>& rows)
    {
        line(fmt::format("| {} | |", first));
        line("|---|---|");
        for(const auto& [name, markdown]: rows) { line(fmt::format("| {} | {} |", name, in_table(markdown))); }
        line();
    }

    void
    write_documentation(const Page& page, const std::string& type_name, const Documentation& x)
    {
        if(x.result)
        {
            paragraph("**Returns** " + x.result->text);
        }
        if(x.see.empty() == false)
        {
            line("**See also**");
            line();
            for(const auto& see: x.see)
            {
                const auto target = is_link(see.name) ? std::nullopt : find_target(page, type_name, see.name);
                const auto name = is_link(see.name) ? fmt::format("<{}>", see.name) : target ? fmt::format("[`{}`]({})", see.name, link_to(page, *target)) : fmt::format("`{}`", see.name);
                line(fmt::format("- {}{}{}", name, see.text.empty() ? "" : " ", in_table(see.text)));
            }
            line();
        }
        for(const auto& example: x.examples)
        {
            paragraph(example.title.empty() ? "**Example**" : fmt::format("**Example:** {}", example.title));
            code_block(example.source);
        }
    }

    void
    write_item(const Page& page, const Item& item, std::string_view headline)
    {
        line(fmt::format("{} {}", headline, item.title));
        line();
        code_block(item.code);
        if(item.documentation != nullptr) { paragraph(item.documentation->text); }
        if(item.parameters.empty() == false)
        {
            std::vector<std::pair<std::string, std::string>> rows;
            for(const auto& x: item.parameters)
            {
                const auto name =
                    x.argument_name.empty() ? fmt::format("`{}` (without a name)", x.name) :
                    x.argument_name == x.name ? fmt::format("`{}`", x.name) :
                    fmt::format("`{}:` (`{}`)", x.argument_name, x.name);
                rows.emplace_back(name, x.text);
            }
            table("Parameter", rows);
        }
        if(item.members.empty() == false)
        {
            std::vector<std::pair<std::string, std::string>> rows;
            for(const auto& x: item.members) { rows.emplace_back(fmt::format("`{}`", in_table(x.code)), x.text); }
            table(item.member_title, rows);
        }
        if(item.documentation != nullptr) { write_documentation(page, item.type_name, *item.documentation); }
        for(const auto& x: item.functions) { write_item(page, x, "####"); }
    }

    std::string
    write_page(const Page& page) override
    {
        text = {};
        const auto* documentation = page.module->documentation.get();
        line("# " + page.module->short_name());
        line();
        if(documentation != nullptr)
        {
            paragraph(documentation->text);
            write_documentation(page, "", *documentation);
        }
        for(const auto& section: page.sections)
        {
            std::vector<std::pair<std::string, std::string>> rows;
            for(const auto& x: section.items) { rows.emplace_back(fmt::format("[`{}`](#{})", x.title, x.id), find_brief(x.documentation)); }
            table(section.title, rows);
        }
        for(const auto& section: page.sections)
        {
            line("## " + section.title);
            line();
            for(const auto& x: section.items) { write_item(page, x, "###"); }
        }
        return text.substr(0, text.find_last_not_of('\n') + 1) + "\n";
    }

    std::string
    write_index() override
    {
        text = {};
        line("# " + title);
        line();
        std::vector<std::pair<std::string, std::string>> rows;
        for(const auto& x: pages) { rows.emplace_back(fmt::format("[{}]({}.md)", x.module->short_name(), page_name(*x.module)), find_brief(x.module->documentation.get())); }
        table("Module", rows);
        return text.substr(0, text.find_last_not_of('\n') + 1) + "\n";
    }
};


// --------------------------------------------------------------------------------------------
// markdown with hugo shortcodes

struct HugoWriter : Writer
{
    using Writer::Writer;

    /// Something that looks like the start of a shortcode would stop hugo
    static std::string
    escape_shortcodes(const std::string& markdown)
    {
        std::string ret;
        for(std::size_t index = 0; index < markdown.size(); index += 1)
        {
            const auto rest = std::string_view{markdown}.substr(index);
            if(rest.starts_with("{{<") || rest.starts_with("{{%"))
            {
                ret += "{&#123;";
                index += 1;
                continue;
            }
            ret += markdown[index];
        }
        return ret;
    }

    static std::string
    escape_html(std::string_view source)
    {
        std::string ret;
        for(const char c: source)
        {
            switch(c)
            {
            case '<': ret += "&lt;"; break;
            case '>': ret += "&gt;"; break;
            case '&': ret += "&amp;"; break;
            case '"': ret += "&#34;"; break;
            // never the start of a shortcode
            case '{': ret += "&#123;"; break;
            default: ret += c; break;
            }
        }
        return ret;
    }

    /// In the front matter
    static std::string
    quote_yaml(const std::string& str)
    {
        std::string ret = "'";
        for(const char c: str) { ret += c == '\'' ? "''" : std::string{c}; }
        return ret + "'";
    }

    static std::string
    link_to(const Page& from, const Target& target)
    {
        return target.page == &from ? "#" + target.id : fmt::format("{{{{< relref \"{}.md\" >}}}}#{}", page_name(*target.page->module), target.id);
    }

    /// Code with links to everything that is documented, and the same classes that hugo uses for the colors
    std::string
    highlight(const Page& page, const std::string& declared_name, const std::string& code, const std::string& declared_id = "") const
    {
        IgnoreErrors ignore_errors;
        const auto source = std::make_shared<Source>("", code);
        const auto scanned = scan_tokens(source, &ignore_errors);

        std::string ret;
        std::size_t end = 0;
        // comments aren't tokens
        const auto add_between = [&](std::size_t start)
        {
            const auto between = std::string_view{code}.substr(end, start - end);
            const auto is_comment = between.find('/') != std::string_view::npos;
            ret += is_comment ? fmt::format("<span class=\"c1\">{}</span>", escape_html(between)) : escape_html(between);
        };
        auto is_after_dot = false;
        const auto is_enum = code.starts_with("enum ") && code.starts_with("enum union ") == false;
        for(std::size_t index = 0; index < scanned.tokens.size(); index += 1)
        {
            const auto& token = scanned.tokens[index];
            if(token.type == TokenType::EOF || token.offset.start < end) { continue; }
            add_between(token.offset.start);
            end = token.offset.end;
            const auto lexeme = escape_html(token.lexeme);
            const auto name = std::string{token.lexeme};
            const auto is_name = token.type == TokenType::IDENTIFIER || token.type == TokenType::MACRO;
            const auto next = index + 1 < scanned.tokens.size() ? scanned.tokens[index + 1].type : TokenType::EOF;
            // in a declaration, the names of parameters, fields, variants and enum values are something new
            const auto is_new = next == TokenType::COLON || (declared_name.empty() == false && ((next == TokenType::LEFT_BRACE && code[end] == ' ') || is_enum));
            const auto target = is_name && is_after_dot == false && is_new == false && name != declared_name ? find_target(page, "", name) : std::nullopt;
            const auto css =
                is_name && name == declared_name ? "nf" :
                is_name ? "" :
                is_keyword(token.lexeme) ? "k" :
                token.type == TokenType::NUMBER_INT || token.type == TokenType::NUMBER_FLOAT ? "m" :
                token.type == TokenType::STRING || token.type == TokenType::FORMAT_START || token.type == TokenType::FORMAT_TEXT || token.type == TokenType::FORMAT_END ? "s" :
                "";
            is_after_dot = token.type == TokenType::DOT;
            if(is_name && name == declared_name && declared_id.empty() == false) { ret += fmt::format("<a class=\"nf\" href=\"#{}\">{}</a>", declared_id, lexeme); }
            else if(target) { ret += fmt::format("<a href=\"{}\">{}</a>", link_to(page, *target), lexeme); }
            else if(std::string_view{css}.empty()) { ret += lexeme; }
            else { ret += fmt::format("<span class=\"{}\">{}</span>", css, lexeme); }
        }
        add_between(code.size());
        return ret;
    }

    void
    write_text(const std::string& markdown)
    {
        if(markdown.empty()) { return; }
        line("{{< api-text >}}");
        line(escape_shortcodes(markdown));
        line("{{< /api-text >}}");
    }

    void
    write_code(const Page& page, const std::string& declared_name, const std::string& code, const std::string& declared_id = "")
    {
        line(fmt::format("{{{{< api-code >}}}}{}{{{{< /api-code >}}}}", highlight(page, declared_name, code, declared_id)));
    }

    /// Something in the title, that already is html
    void
    write_section(const std::string& section_title, const std::function<void()>& write_content)
    {
        line(fmt::format("{{{{< api-section >}}}}{{{{< api-title >}}}}{}{{{{< /api-title >}}}}", escape_html(section_title)));
        write_content();
        line("{{< /api-section >}}");
    }

    /// `name` is html
    void
    write_row(const std::string& name, const std::string& markdown)
    {
        line(fmt::format("{{{{< api-row >}}}}{{{{< api-name >}}}}{}{{{{< /api-name >}}}}", name));
        write_text(markdown);
        line("{{< /api-row >}}");
    }

    void
    write_documentation(const Page& page, const std::string& type_name, const Documentation& x)
    {
        if(x.result)
        {
            write_section("Returns", [&]() { write_text(x.result->text); });
        }
        if(x.see.empty() == false)
        {
            write_section("See also", [&]()
            {
                for(const auto& see: x.see)
                {
                    const auto target = is_link(see.name) ? std::nullopt : find_target(page, type_name, see.name);
                    const auto name = escape_html(see.name);
                    write_row
                    (
                        is_link(see.name) ? fmt::format("<a href=\"{}\">{}</a>", name, name) :
                        target ? fmt::format("<a href=\"{}\"><code>{}</code></a>", link_to(page, *target), name) :
                        fmt::format("<code>{}</code>", name),
                        see.text
                    );
                }
            });
        }
        for(const auto& example: x.examples)
        {
            write_section(example.title.empty() ? "Example" : "Example: " + example.title, [&]() { write_code(page, "", example.source); });
        }
    }

    void
    write_item(const Page& page, const Item& item)
    {
        line(fmt::format("{{{{< api-item id=\"{}\" name=\"{}\" >}}}}", item.id, escape_html(item.title)));
        write_code(page, item.name, item.code);
        if(item.documentation != nullptr) { write_text(item.documentation->text); }
        if(item.parameters.empty() == false)
        {
            write_section("Parameters", [&]()
            {
                for(const auto& x: item.parameters)
                {
                    const auto name = fmt::format("<code>{}</code>", escape_html(x.name));
                    write_row
                    (
                        x.argument_name.empty() ? name + " (without a name)" :
                        x.argument_name == x.name ? name :
                        fmt::format("<code>{}:</code> ({})", escape_html(x.argument_name), name),
                        x.text
                    );
                }
            });
        }
        if(item.members.empty() == false)
        {
            write_section(item.member_title, [&]()
            {
                for(const auto& x: item.members) { write_row(fmt::format("<code>{}</code>", highlight(page, item.name, x.code)), x.text); }
            });
        }
        if(item.documentation != nullptr) { write_documentation(page, item.type_name, *item.documentation); }
        for(const auto& x: item.functions) { write_item(page, x); }
        line("{{< /api-item >}}");
    }

    void
    write_front_matter(const std::string& page_title, const std::string& summary)
    {
        line("---");
        line("title: " + quote_yaml(page_title));
        // a empty one would be generated from the content
        line("summary: " + (summary.empty() ? "\" \"" : quote_yaml(summary)));
        line("---");
        line();
    }

    /// The first line in the code is enough in a list
    std::string
    first_line(const std::string& code) const
    {
        const auto ret = code.substr(0, code.find('\n'));
        return ret.ends_with('(') ? ret + "...)" : ret;
    }

    std::string
    write_page(const Page& page) override
    {
        text = {};
        const auto* documentation = page.module->documentation.get();
        write_front_matter(page.module->short_name(), find_brief(documentation));
        if(documentation != nullptr)
        {
            line(escape_shortcodes(documentation->text));
            line();
            write_documentation(page, "", *documentation);
        }
        for(const auto& section: page.sections)
        {
            line(fmt::format("{{{{< api-list title=\"{}\" >}}}}", section.title));
            for(const auto& x: section.items)
            {
                line("{{< api-entry >}}");
                write_code(page, x.name, first_line(x.code), x.id);
                write_text(find_brief(x.documentation));
                line("{{< /api-entry >}}");
            }
            line("{{< /api-list >}}");
        }
        for(const auto& section: page.sections)
        {
            line();
            line(fmt::format("## {} in detail", section.title));
            line();
            for(const auto& x: section.items) { write_item(page, x); }
        }
        return std::move(text);
    }

    std::string
    write_index() override
    {
        text = {};
        write_front_matter(title, "");
        return std::move(text);
    }
};


}}


namespace cz
{


std::vector<GeneratedFile>
generate_markdown(const std::vector<DocumentedModule>& modules, const std::string& title, MarkdownFormat format)
{
    std::vector<Page> pages;
    for(const auto& x: modules) { pages.emplace_back(std::move(PageMaker{x}.page)); }

    std::unique_ptr<Writer> writer;
    if(format == MarkdownFormat::hugo) { writer = std::make_unique<HugoWriter>(pages, title); }
    else { writer = std::make_unique<PlainWriter>(pages, title); }

    std::vector<GeneratedFile> ret;
    for(const auto& page: pages) { ret.emplace_back(GeneratedFile{page_name(*page.module) + ".md", writer->write_page(page)}); }
    // hugo uses _index.md for a folder
    ret.emplace_back(GeneratedFile{format == MarkdownFormat::hugo ? "_index.md" : "readme.md", writer->write_index()});
    return ret;
}


}
