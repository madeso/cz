#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <exception>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

#include "exit_codes/exit_codes.h"

#include "cz/file.h"
#include "cz/json.h"
#include "cz/language_server.h"


namespace
{


/// How long to wait for more messages before looking for errors, since that is slow and a editor sends one for each key
constexpr auto idle_time = std::chrono::milliseconds{150};

constexpr std::size_t max_message_size = 256 * 1024 * 1024;


/// Messages that aren't handled yet. They are read in a thread of its own, to know if a request is cancelled.
struct MessageQueue
{
    std::mutex mutex;
    std::condition_variable has_more;
    std::deque<cz::Json> messages;
    std::set<std::string> cancelled; // the ids, as json
    bool is_closed = false;

    void
    add(cz::Json message)
    {
        const auto lock = std::lock_guard{mutex};
        if(message["method"].as_string() == "$/cancelRequest") { cancelled.insert(message["params"]["id"].to_string()); }
        else { messages.emplace_back(std::move(message)); }
        has_more.notify_one();
    }

    void
    close()
    {
        const auto lock = std::lock_guard{mutex};
        is_closed = true;
        has_more.notify_one();
    }

    /// Returns nullopt if there is nothing for some time, or if there never will be anything more
    std::optional<cz::Json>
    wait(bool is_forever)
    {
        auto lock = std::unique_lock{mutex};
        const auto is_done = [this] { return messages.empty() == false || is_closed; };
        if(is_forever) { has_more.wait(lock, is_done); }
        else { has_more.wait_for(lock, idle_time, is_done); }
        if(messages.empty()) { return std::nullopt; }
        auto ret = std::move(messages.front());
        messages.pop_front();
        return ret;
    }

    bool
    is_cancelled(const cz::Json& message)
    {
        const auto lock = std::lock_guard{mutex};
        return message["id"].is_null() == false && cancelled.erase(message["id"].to_string()) > 0;
    }

    bool
    is_finished()
    {
        const auto lock = std::lock_guard{mutex};
        return is_closed && messages.empty();
    }
};


/// Returns nullopt at the end of the input
std::optional<std::string>
read_message()
{
    std::size_t size = 0;
    std::string line;
    while(std::getline(std::cin, line))
    {
        if(line.ends_with('\r')) { line.pop_back(); }
        if(line.empty())
        {
            if(size == 0) { continue; }
            if(size > max_message_size) { return std::nullopt; }
            auto text = std::string(size, '\0');
            return std::cin.read(text.data(), static_cast<std::streamsize>(size)) ? std::optional{std::move(text)} : std::nullopt;
        }
        constexpr std::string_view header = "Content-Length:";
        if(line.starts_with(header)) { size = static_cast<std::size_t>(std::strtoull(line.c_str() + header.size(), nullptr, 10)); }
    }
    return std::nullopt;
}


void
send(const cz::Json& message)
{
    const auto text = message.to_string();
    std::cout << "Content-Length: " << text.size() << "\r\n\r\n" << text << std::flush;
}


int
print_usage(std::ostream& stream, int exit_code)
{
    stream <<
        "Usage: cz_language_server [--std dir]\n"
        "Speaks the language server protocol on stdin and stdout, and is started by a editor.\n"
        "\n"
        "--std dir  the folder with the standard library, " << CZ_STD_DIR << " if it isn't specified\n";
    return exit_code;
}


}


int
main(int argc, char** argv)
{
    auto std_dir = std::filesystem::path{CZ_STD_DIR};
    for(int index = 1; index < argc; index += 1)
    {
        const auto argument = std::string{argv[index]};
        if(argument == "--std" && index + 1 < argc)
        {
            index += 1;
            std_dir = argv[index];
        }
        else if(argument == "-h" || argument == "--help") { return print_usage(std::cout, EXIT_SUCCESS); }
        // editors add this to tell what to use, and it is the only way
        else if(argument != "--stdio") { return print_usage(std::cerr, exit_codes::incorrect_usage); }
    }

#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif

#ifdef _MSC_VER
    // there is no one that can answer a dialog
    _set_error_mode(_OUT_TO_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif

    MessageQueue queue;
    auto reader = std::thread{[&queue]
    {
        while(const auto text = read_message())
        {
            auto message = cz::parse_json(*text);
            if(message) { queue.add(std::move(*message)); }
        }
        queue.close();
    }};
    // it can't be stopped while it waits for input
    reader.detach();

    auto server = cz::LanguageServer{std_dir, cz::read_file, cz::list_cz_files};
    auto is_changed = false;
    while(server.exit_code.has_value() == false && queue.is_finished() == false)
    {
        try
        {
            if(const auto message = queue.wait(is_changed == false))
            {
                if(queue.is_cancelled(*message))
                {
                    send(cz::Json::object({{"jsonrpc", "2.0"}, {"id", (*message)["id"]}, {"error", cz::Json::object({{"code", -32800}, {"message", "Cancelled"}})}}));
                    continue;
                }
                is_changed = is_changed || (*message)["id"].is_null();
                for(const auto& answer: server.handle(*message)) { send(answer); }
            }
            else if(is_changed)
            {
                is_changed = false;
                for(const auto& x: server.find_diagnostics()) { send(x); }
            }
        }
        catch(const std::exception& error) { std::cerr << error.what() << "\n"; }
    }
    // the thread could still be reading, so don't destroy what it uses
    std::cout << std::flush;
    std::_Exit(server.exit_code.value_or(EXIT_SUCCESS));
}
