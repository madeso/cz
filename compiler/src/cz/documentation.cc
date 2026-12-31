#include "cz/documentation.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <vector>

#include <fmt/format.h>

#include "cz/modules.h"
#include "cz/errorhandler.h"


namespace cz { namespace {


/// A module can pass on names from another module, this only stops if there is a cycle
constexpr std::size_t max_import_depth = 100;


template<typename T>
const T*
find_declaration(const std::vector<T>& declarations, const std::string& name)
{
    const auto found = std::find_if(declarations.begin(), declarations.end(), [&name](const T& x) { return x.name == name; });
    return found != declarations.end() ? &*found : nullptr;
}


bool
has_member(const Module& module, const std::string& type_name, const std::string& member)
{
    if(const auto* x = find_declaration(module.structs, type_name))
    {
        return find_declaration(x->fields, member) != nullptr || find_declaration(x->functions, member) != nullptr;
    }
    if(const auto* x = find_declaration(module.unions, type_name)) { return find_declaration(x->variants, member) != nullptr; }
    if(const auto* x = find_declaration(module.enums, type_name)) { return find_declaration(x->values, member) != nullptr; }
    if(const auto* x = find_declaration(module.traits, type_name)) { return find_declaration(x->functions, member) != nullptr; }
    return false;
}


bool
is_declared(const Module& module, const std::string& name)
{
    return find_declaration(module.structs, name) != nullptr
        || find_declaration(module.unions, name) != nullptr
        || find_declaration(module.typedefs, name) != nullptr
        || find_declaration(module.enums, name) != nullptr
        || find_declaration(module.traits, name) != nullptr
        || find_declaration(module.functions, name) != nullptr
        || find_declaration(module.overloads, name) != nullptr
        || std::any_of(module.consts.begin(), module.consts.end(), [&name](const ConstDeclaration& x) { return x.variable->name == name; })
        || std::any_of(module.macros.begin(), module.macros.end(), [&name](const auto& x) { return x->name == name; });
}


const Module*
find_module(const Program& program, const std::string& name)
{
    const auto found = std::find_if(program.modules.begin(), program.modules.end(), [&name](const auto& x) { return x->name == name; });
    return found != program.modules.end() ? found->get() : nullptr;
}


struct Owner
{
    const Module* module;
    std::string name; // could be something else than in the module that imports it
};


/// The module where something is declared
std::optional<Owner>
find_owner(const Program& program, const Module& from, const std::string& name, std::size_t depth = 0)
{
    if(is_declared(from, name))
    {
        return Owner{&from, name};
    }
    // the ones with a name are used before #all
    for(const auto is_all: {false, true})
    {
        for(const auto& import: from.imports)
        {
            const auto imported = std::find_if(import.names.begin(), import.names.end(), [&name](const ImportedName& x) { return x.local_name == name; });
            const auto is_found = import.all.has_value() == is_all && imported != import.names.end() && depth < max_import_depth;
            const auto* module = is_found ? find_module(program, import.module_name) : nullptr;
            if(module != nullptr)
            {
                return find_owner(program, *module, imported->name, depth + 1);
            }
        }
    }
    return std::nullopt;
}


struct DocumentationChecker
{
    const Program& program;
    Module& module;
    ErrorHandler* error_handler;
    int errors = 0;

    void
    error(const Offset& offset, const std::string& message)
    {
        errors += 1;
        error_handler->on_error(offset, message);
    }

    /// What can be used in a #param
    struct Parameter
    {
        std::string name;
        std::string argument_name;
        Offset offset;
        bool is_optional; // it isn't strange if this is the only one that isn't documented
    };

    static std::vector<Parameter>
    find_parameters(const std::vector<TypeParameter>& parameters)
    {
        std::vector<Parameter> ret;
        for(const auto& x: parameters) { ret.emplace_back(Parameter{x.name, "", x.offset, true}); }
        return ret;
    }

    void
    check(const std::string& type_name, const Documentation& documentation)
    {
        for(const auto& x: documentation.see)
        {
            if(x.name.empty() || is_link(x.name))
            {
                continue;
            }
            const auto found = find_documented(program, module, type_name, x.name);
            if(found.has_value() == false)
            {
                error(x.offset, fmt::format("There is no '{}' to see, it needs to be declared in this module or imported", x.name));
            }
            else if(found->module != &module)
            {
                module.imports_in_documentation.insert(split_documented(module, x.name).first);
            }
        }
    }

    void
    check_parameters(const Documentation& documentation, const std::string& name, const std::vector<Parameter>& parameters)
    {
        std::set<std::string> documented;
        for(const auto& x: documentation.parameters)
        {
            if(x.name.empty())
            {
                continue;
            }
            const auto is_known = std::any_of(parameters.begin(), parameters.end(), [&x](const Parameter& p) { return p.name == x.name; });
            const auto by_argument = std::find_if(parameters.begin(), parameters.end(), [&x](const Parameter& p) { return p.argument_name == x.name; });
            if(is_known == false && by_argument != parameters.end())
            {
                error(x.offset, fmt::format("Write #param {} instead, that is the name in the function", by_argument->name));
                documented.insert(by_argument->name);
            }
            else if(is_known == false)
            {
                error(x.offset, fmt::format("'{}' has no parameter named '{}'", name, x.name));
            }
            else if(documented.insert(x.name).second == false)
            {
                error(x.offset, fmt::format("'{}' is already documented", x.name));
            }
        }

        const auto is_missing = [&documented](const Parameter& x) { return x.is_optional == false && documented.contains(x.name) == false; };
        const auto has_some = std::any_of(parameters.begin(), parameters.end(), [&](const Parameter& x) { return x.is_optional == false && is_missing(x) == false; });
        for(const auto& x: parameters)
        {
            if(has_some && documentation.has_error == false && is_missing(x))
            {
                error_handler->on_warning(x.offset, fmt::format("The parameter '{}' isn't documented, but others in '{}' are", x.name, name));
            }
        }
    }

    void
    check_result(const Documentation& documentation, const std::string& name, bool is_function, bool is_returning)
    {
        if(documentation.result && is_returning == false)
        {
            error(documentation.result->offset, is_function ? fmt::format("'{}' doesn't return anything", name) : "#return can only be used for functions");
        }
    }

    /// Something that isn't a function
    void
    check_declaration(const std::shared_ptr<const Documentation>& documentation, const std::string& name, const std::vector<Parameter>& parameters)
    {
        if(documentation != nullptr)
        {
            check_parameters(*documentation, name, parameters);
            check_result(*documentation, name, false, false);
        }
    }

    void
    check_function(const FunctionDeclaration& x)
    {
        if(x.documentation == nullptr)
        {
            return;
        }
        auto parameters = find_parameters(x.type_parameters);
        for(const auto& parameter: x.parameters)
        {
            parameters.emplace_back(Parameter{parameter.name, parameter.argument_name, parameter.offset, parameter.name == "_"});
        }
        check_parameters(*x.documentation, x.name, parameters);
        check_result(*x.documentation, x.name, true, x.return_type.has_value());
    }

    /// Fields, variants and enum values are shown as a list, so there is no room for more
    void
    check_member(const std::shared_ptr<const Documentation>& documentation)
    {
        if(documentation == nullptr)
        {
            return;
        }
        std::vector<Offset> tags;
        for(const auto& x: documentation->parameters) { tags.emplace_back(x.offset); }
        for(const auto& x: documentation->see) { tags.emplace_back(x.offset); }
        for(const auto& x: documentation->examples) { tags.emplace_back(x.offset); }
        if(documentation->result) { tags.emplace_back(documentation->result->offset); }
        for(const auto& x: tags) { error(x, "Tags can't be used here, write them for the type instead"); }
    }

    void
    check_fields(const std::vector<FieldDeclaration>& fields)
    {
        for(const auto& x: fields) { check_member(x.documentation); }
    }

    void
    check_module()
    {
        for_each_documentation(module, [this](const std::string& type_name, const Documentation& x) { check(type_name, x); });

        check_declaration(module.documentation, module.name, {});
        for(const auto& x: module.structs)
        {
            check_declaration(x.documentation, x.name, find_parameters(x.type_parameters));
            check_fields(x.fields);
            for(const auto& function: x.functions) { check_function(function); }
        }
        for(const auto& x: module.unions)
        {
            check_declaration(x.documentation, x.name, find_parameters(x.type_parameters));
            for(const auto& variant: x.variants)
            {
                check_member(variant.documentation);
                if(variant.fields) { check_fields(*variant.fields); }
            }
        }
        for(const auto& x: module.enums)
        {
            check_declaration(x.documentation, x.name, {});
            for(const auto& value: x.values) { check_member(value.documentation); }
        }
        for(const auto& x: module.typedefs) { check_declaration(x.documentation, x.name, find_parameters(x.type_parameters)); }
        for(const auto& x: module.traits)
        {
            check_declaration(x.documentation, x.name, find_parameters(x.type_parameters));
            for(const auto& function: x.functions) { check_function(function); }
        }
        for(const auto& x: module.consts) { check_declaration(x.documentation, x.variable->name, {}); }
        for(const auto& x: module.functions) { check_function(x); }
        for(const auto& x: module.overloads) { check_declaration(x.documentation, x.name, {}); }
        for(const auto& x: module.macros)
        {
            std::vector<Parameter> parameters;
            for(const auto& parameter: x->parameters)
            {
                if(parameter.name.empty() == false) { parameters.emplace_back(Parameter{parameter.name, "", parameter.offset, false}); }
                for(const auto& body: parameter.bodies) { parameters.emplace_back(Parameter{body.name, "", body.offset, false}); }
            }
            check_declaration(x->documentation, x->name, parameters);
        }
    }
};


}}


namespace cz
{


std::set<std::string>
find_exported_names(const Module& module)
{
    std::set<std::string> ret;
    const auto add_all = [&ret](const auto& declarations)
    {
        for(const auto& x: declarations)
        {
            if(x.is_exported) { ret.insert(x.name); }
        }
    };
    add_all(module.structs);
    add_all(module.unions);
    add_all(module.typedefs);
    add_all(module.enums);
    add_all(module.traits);
    add_all(module.functions);
    add_all(module.overloads);
    for(const auto& x: module.consts)
    {
        if(x.is_exported) { ret.insert(x.variable->name); }
    }
    for(const auto& x: module.macros)
    {
        if(x->is_exported) { ret.insert(x->name); }
    }
    for(const auto& import: module.imports)
    {
        for(const auto& name: import.names)
        {
            if(import.is_export) { ret.insert(name.local_name); }
        }
    }
    return ret;
}


bool
is_link(const std::string& name)
{
    return name.find("://") != std::string::npos;
}


std::pair<std::string, std::string>
split_documented(const Module& from, const std::string& name)
{
    auto dot = name.find('.');
    if(dot == std::string::npos) { return {name, ""}; }
    const auto is_module = std::any_of(from.imports.begin(), from.imports.end(), [&](const ImportDeclaration& x) { return x.all && x.all->name == name.substr(0, dot); });
    if(is_module) { dot = name.find('.', dot + 1); }
    return dot == std::string::npos ? std::pair{name, std::string{}} : std::pair{name.substr(0, dot), name.substr(dot + 1)};
}


std::optional<DocumentedName>
find_documented(const Program& program, const Module& from, std::string_view type_name, const std::string& name)
{
    const auto [declared, member] = split_documented(from, name);
    if(member.empty())
    {
        if(const auto type = std::string{type_name}; type.empty() == false && has_member(from, type, name))
        {
            return DocumentedName{&from, type, name};
        }
        const auto owner = find_owner(program, from, declared);
        return owner ? std::optional{DocumentedName{owner->module, owner->name, ""}} : std::nullopt;
    }

    const auto owner = find_owner(program, from, declared);
    if(owner.has_value() == false || has_member(*owner->module, owner->name, member) == false)
    {
        return std::nullopt;
    }
    return DocumentedName{owner->module, owner->name, member};
}


void
for_each_documentation(const Module& module, const std::function<void(const std::string& type_name, const Documentation&)>& on_documentation)
{
    const auto add = [&on_documentation](const std::string& type_name, const std::shared_ptr<const Documentation>& documentation)
    {
        if(documentation != nullptr) { on_documentation(type_name, *documentation); }
    };
    const auto add_functions = [&add](const auto& type)
    {
        for(const auto& x: type.functions) { add(type.name, x.documentation); }
    };
    add("", module.documentation);
    for(const auto& x: module.consts) { add("", x.documentation); }
    for(const auto& x: module.typedefs) { add(x.name, x.documentation); }
    for(const auto& x: module.enums) { add(x.name, x.documentation); }
    for(const auto& x: module.unions) { add(x.name, x.documentation); }
    for(const auto& x: module.traits)
    {
        add(x.name, x.documentation);
        add_functions(x);
    }
    for(const auto& x: module.structs)
    {
        add(x.name, x.documentation);
        add_functions(x);
    }
    for(const auto& x: module.functions) { add("", x.documentation); }
    for(const auto& x: module.overloads) { add("", x.documentation); }
    for(const auto& x: module.macros) { add("", x->documentation); }
}


int
check_documentation(const Program& program, ErrorHandler* error_handler)
{
    int errors = 0;
    for(const auto& module: program.modules)
    {
        auto checker = DocumentationChecker{program, *module, error_handler};
        checker.check_module();
        errors += checker.errors;
    }
    return errors;
}


std::shared_ptr<Module>
make_example_module(const Module& module)
{
    std::vector<const DocumentationExample*> examples;
    for_each_documentation(module, [&examples](const std::string&, const Documentation& x)
    {
        for(const auto& example: x.examples) { examples.emplace_back(&example); }
    });
    if(examples.empty())
    {
        return nullptr;
    }

    auto ret = std::make_shared<Module>();
    ret->name = module.name + "_examples";
    ret->source = module.source;
    ret->library = module.library;
    ret->next_statement_uid = module.next_statement_uid;
    ret->next_expression_uid = module.next_expression_uid;

    // several examples can import the same thing
    std::set<std::pair<std::string, std::string>> imported;
    std::set<std::string> imported_names;
    for(const auto* example: examples)
    {
        for(auto import: example->imports)
        {
            const auto path = std::filesystem::path{find_import_filename(import.module_name, import.is_file)}.lexically_normal().generic_string();
            std::erase_if(import.names, [&](const ImportedName& x)
            {
                imported_names.insert(x.local_name);
                return imported.insert({path, x.name + ":" + x.local_name}).second == false;
            });
            const auto is_new = import.all && imported.insert({path, "#all:" + import.all->name}).second;
            if(import.names.empty() == false || is_new || import.is_for_templates) { ret->imports.emplace_back(std::move(import)); }
        }
    }

    const auto exported = find_exported_names(module);
    for(const auto* example: examples)
    {
        auto import = ImportDeclaration{false, module.name, example->offset, {}};
        import.written_name = module.name; // it is already found
        for(const auto& name: example->names)
        {
            if(exported.contains(name) && imported_names.insert(name).second)
            {
                // the name could also be something else in the example
                import.names.emplace_back(ImportedName{{Attribute{"unused", example->offset, {}}}, name, example->offset, name, example->offset});
            }
        }
        if(import.names.empty() == false) { ret->imports.emplace_back(std::move(import)); }
    }

    for(std::size_t index = 0; index < examples.size(); index += 1)
    {
        const auto& example = *examples[index];
        auto function = *example.function;
        function.name = fmt::format("example_{}", index + 1);
        function.test_name = fmt::format("example in {}{}{}", module.short_name(), example.title.empty() ? "" : ": ", example.title);
        function.test_tags = {"example"};
        ret->has_unnamed_calls = ret->has_unnamed_calls || example.has_unnamed_calls;
        ret->embedded.insert(ret->embedded.end(), example.embedded.begin(), example.embedded.end());
        ret->functions.emplace_back(std::move(function));
    }
    return ret;
}


}
