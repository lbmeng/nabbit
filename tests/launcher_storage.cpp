// Exercise the native archive code with independently generated Python fixtures
#include "saves.h"
#include "diagnostics.h"
#include <iostream>

using namespace launcher;

static Json execute(const Json &request)
{
    auto user = path_of(request.at("user").get<std::string>());
    auto action = request.at("action").get<std::string>();
    auto path = path_of(request.value("path", ""));
    if (action == "diagnostic") {
        export_diagnostics(path, user, path_of(request.at("workspace").get<std::string>()),
                           request.value("version", "unknown"), request.value("chinese", false));
        return utf8(path);
    }
    Saves store(user, request.at("profile").get<std::string>());
    if (action == "export")
        return utf8(store.export_to(path));
    if (action == "backup")
        return utf8(store.backup());
    if (action == "prune")
        return store.prune(request.at("keep").get<size_t>());
    if (action == "restore") {
        auto result = store.restore(path, [&] {
            if (request.value("interrupt", false))
                throw Cancelled();
        });
        return {{"generation", result.generation},
                {"backup", result.backup.empty() ? Json(nullptr) : Json(utf8(result.backup))}};
    }
    throw std::runtime_error("Unknown test command");
}

int main()
try {
    Json request;
    std::cin >> request;
    auto result = execute(request);
    std::cout << result.dump() << '\n';
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
