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
