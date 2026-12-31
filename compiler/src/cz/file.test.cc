#include "catch2/catch_test_macros.hpp"

#include "cz/cpp_generator.h"
#include "cz/file.h"
#include "cz/test.h"


namespace
{
    /// a new folder that is removed when the test is done
    struct TemporaryFolder
    {
        std::filesystem::path path = std::filesystem::temp_directory_path() / "cz_file_test";

        TemporaryFolder()
        {
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path);
        }

        ~TemporaryFolder()
        {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }

        TemporaryFolder(const TemporaryFolder&) = delete;
        void operator=(const TemporaryFolder&) = delete;
    };

    /// returns the names of the files that were written
    std::vector<std::string>
    generate_to(const std::filesystem::path& dir, const Files& files)
    {
        const auto out = check_files(files);
        REQUIRE(out.errors.empty());

        std::vector<std::string> ret;
        for(const auto& file: cz::generate_cpp(out.checked))
        {
            const auto result = cz::write_file_if_different(dir / file.name, file.content);
            REQUIRE(result != cz::WriteResult::failed);
            CHECK(cz::read_file(dir / file.name) == file.content);
            if(result == cz::WriteResult::written)
            {
                ret.emplace_back(file.name);
            }
        }
        return ret;
    }
}


TEST_CASE("only changed files are written", "[file]")
{
    const TemporaryFolder folder;
    auto files = Files
    {
        {"main.cz", "from a import f; func main(): int { return f(); }"},
        {"a.cz", "export func f(): int { return 1; }"}
    };
    using Names = std::vector<std::string>;

    CHECK(generate_to(folder.path, files) == Names{"a.hpp", "a.cpp", "main.hpp", "main.cpp"});

    // set a old timestamp to notice if the file is written
    const auto old = std::filesystem::last_write_time(folder.path / "a.cpp") - std::chrono::hours{1};
    std::filesystem::last_write_time(folder.path / "a.cpp", old);
    CHECK(generate_to(folder.path, files) == Names{});
    CHECK(std::filesystem::last_write_time(folder.path / "a.cpp") == old);

    files["a.cz"] = "export func f(): int { return 2; }";
    CHECK(generate_to(folder.path, files) == Names{"a.cpp"});
    CHECK(std::filesystem::last_write_time(folder.path / "a.cpp") != old);
}


TEST_CASE("missing files", "[file]")
{
    const TemporaryFolder folder;
    CHECK(cz::read_file(folder.path / "missing").has_value() == false);
    CHECK(cz::read_file(folder.path).has_value() == false);
    CHECK(cz::write_file_if_different(folder.path / "missing" / "file", "") == cz::WriteResult::failed);
}


TEST_CASE("list files", "[file]")
{
    const TemporaryFolder folder;
    for(const auto* name: {"b.cz", "a.cz", "a.txt", "sub/deep/c.cz", ".hidden/d.cz"})
    {
        const auto path = folder.path / name;
        std::filesystem::create_directories(path.parent_path());
        REQUIRE(cz::write_file_if_different(path, "") == cz::WriteResult::written);
    }

    // names outside of the code page can't always be converted to strings, but that shouldn't throw
    const auto unusual = folder.path / std::filesystem::path{u8"\u65e5\u672c"};
    std::filesystem::create_directories(unusual);
    REQUIRE(cz::write_file_if_different(unusual / "e.cz", "") == cz::WriteResult::written);

    const auto list = [&folder](bool include_sub_folders)
    {
        std::vector<std::string> ret;
        for(const auto& path: cz::list_cz_files(folder.path, include_sub_folders))
        {
            if(path.parent_path().filename() != std::filesystem::path{u8"\u65e5\u672c"})
            {
                ret.emplace_back(path.lexically_relative(folder.path).generic_string());
            }
        }
        return ret;
    };
    using Names = std::vector<std::string>;
    CHECK(list(false) == Names{"a.cz", "b.cz"});
    CHECK(list(true) == Names{"a.cz", "b.cz", "sub/deep/c.cz"});
    CHECK(cz::list_cz_files(folder.path / "missing", true).empty());
}


TEST_CASE("depfile", "[file]")
{
    CHECK(cz::generate_depfile("a.stamp", {}) == "a.stamp:\n");
    CHECK(cz::generate_depfile("out/a.stamp", {"C:/my files/a.cz", "b#$1.txt", std::filesystem::path{u8"\u00e5.txt"}}) == "out/a.stamp: \\\n  C:/my\\ files/a.cz \\\n  b\\#$$1.txt \\\n  \xc3\xa5.txt\n");
}
