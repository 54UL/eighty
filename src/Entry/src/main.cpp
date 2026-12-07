#include <Framework.hpp>
#include <main.hpp>
#include <UI/UI.hpp>
#include <memory>

using namespace eighty;

int main(int argc, char* argv[])
{
    std::shared_ptr<App> app = std::make_shared<SDL2App>(COMPILED_EXEC_NAME, true /* trayIcon */);
    std::shared_ptr<Globals> globals = std::make_shared<Globals>();
    auto engine = std::make_shared<Engine>(app);

    Dependency::Register<Globals>(globals);
    Dependency::Register<Engine>(engine);

    auto ui = std::make_shared<UI>(engine);
    app->AddExecutionPipeline(ui);

    if (app->Init(argc, argv))
        return 1;

    int exitCode = app->Exec();

    Dependency::Clear();

    return exitCode;
}
