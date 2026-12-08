#include <UI/ServerLauncherPanel.hpp>
#include <UI/UIConstants.hpp>
#include <imgui.h>
#include <spdlog/spdlog.h>
#include <filesystem>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <array>

#include <Platform.hpp>
#ifdef _WIN32
#  include <windows.h>
#else
#  include <sys/wait.h>
#  include <signal.h>
#  include <fcntl.h>
#endif

namespace fs = std::filesystem;

namespace eighty
{
    ServerLauncherPanel::ServerLauncherPanel(UIContext& ctx)
        : ctx_(ctx)
    {
        serverBinaryPath_ = FindServerBinary();

        const char* claude = std::getenv("CLAUDE_API_KEY");
        if (claude) strncpy(config_.claudeKey, claude, sizeof(config_.claudeKey) - 1);
    }

    ServerLauncherPanel::~ServerLauncherPanel()
    {
        StopServer();
        if (processThread_.joinable())
            processThread_.join();
    }

    std::string ServerLauncherPanel::FindServerBinary() const
    {
        std::vector<std::string> candidates;

#ifdef _WIN32
        constexpr const char* kServerBin = "eighty-server.exe";
#else
        constexpr const char* kServerBin = "eighty-server";
#endif
        std::string exeDir = platform::GetExecutableDir();
        if (!exeDir.empty())
        {
            fs::path dir(exeDir);
            candidates.push_back((dir / kServerBin).string());
            candidates.push_back((dir / ".." / "Server" / kServerBin).string());
#ifdef _WIN32
            candidates.push_back((dir / ".." / "Server" / "Debug" / kServerBin).string());
            candidates.push_back((dir / ".." / "Server" / "Release" / kServerBin).string());
#endif
        }
        candidates.push_back(kServerBin);

        for (auto& c : candidates)
        {
            if (fs::exists(c))
            {
                spdlog::debug("[ServerLauncher] Found binary: {}", c);
                return fs::canonical(c).string();
            }
        }
        spdlog::warn("[ServerLauncher] Could not find server binary");
        return "";
    }

    std::string ServerLauncherPanel::BuildCommandLine() const
    {
        std::string cmd;
        if (serverBinaryPath_.empty())
            return cmd;

        cmd = "\"" + serverBinaryPath_ + "\"";
        cmd += " --host " + std::string(config_.host);
        cmd += " --port " + std::to_string(config_.port);
        cmd += " --interval " + std::to_string(config_.pollInterval);
        cmd += " --feed-port " + std::to_string(config_.feedPort);
        cmd += " --db \"" + std::string(config_.dbName) + "\"";
        cmd += " --log \"" + std::string(config_.logPath) + "\"";

        if (config_.claudeKey[0])
            cmd += " --claude-key \"" + std::string(config_.claudeKey) + "\"";

        return cmd;
    }

    void ServerLauncherPanel::Launch()
    {
        LaunchServer();
    }

    void ServerLauncherPanel::LaunchServer()
    {
        if (running_.load()) return;
        if (serverBinaryPath_.empty())
        {
            ctx_.PushToast("Server binary not found", ui::kToastError);
            return;
        }

        std::string cmd = BuildCommandLine();

        {
            std::lock_guard<std::mutex> lock(logMutex_);
            logLines_.clear();
            logLines_.push_back("[launcher] Starting: " + cmd);
        }

        running_.store(true);
        exitCode_ = -1;

        if (processThread_.joinable())
            processThread_.join();

        processThread_ = std::thread([this, cmd]() {
#ifdef _WIN32
            STARTUPINFOA si{};
            si.cb = sizeof(si);

            PROCESS_INFORMATION pi{};

            std::string titleEnv = "title Eighty Server && " + cmd;
            std::string shellCmd = "cmd.exe /K \"" + titleEnv + "\"";
            std::string shellMut = shellCmd;

            BOOL ok = CreateProcessA(
                nullptr, shellMut.data(), nullptr, nullptr, FALSE,
                CREATE_NEW_CONSOLE, nullptr, nullptr, &si, &pi);

            if (!ok)
            {
                std::lock_guard<std::mutex> lock(logMutex_);
                logLines_.push_back("[launcher] Failed to start process (error " + std::to_string(GetLastError()) + ")");
                running_.store(false);
                return;
            }

            {
                std::lock_guard<std::mutex> lock(logMutex_);
                logLines_.push_back("[launcher] Server launched (PID " + std::to_string(pi.dwProcessId) + ")");
            }

            processHandle_ = pi.hProcess;
            processPid_    = pi.dwProcessId;
            CloseHandle(pi.hThread);

            WaitForSingleObject(pi.hProcess, INFINITE);

            DWORD ec = 0;
            GetExitCodeProcess(pi.hProcess, &ec);
            exitCode_ = (int)ec;
            CloseHandle(pi.hProcess);
            processHandle_ = nullptr;
            processPid_    = 0;
#else
            std::string termCmd;
            if (system("which gnome-terminal > /dev/null 2>&1") == 0)
                termCmd = "gnome-terminal -- bash -c '" + cmd + "; echo \"[Press Enter to close]\"; read' &";
            else if (system("which xterm > /dev/null 2>&1") == 0)
                termCmd = "xterm -hold -e " + cmd + " &";
            else
                termCmd = cmd;

            int ret = system(termCmd.c_str());
            exitCode_ = ret;
#endif
            running_.store(false);
            std::lock_guard<std::mutex> lock(logMutex_);
            logLines_.push_back("[launcher] Server exited (code " + std::to_string(exitCode_) + ")");
        });
    }

    void ServerLauncherPanel::StopServer()
    {
        if (!running_.load()) return;

#ifdef _WIN32
        if (processPid_ > 0)
        {
            std::string killCmd = "taskkill /T /F /PID " + std::to_string(processPid_);
            system(killCmd.c_str());
        }
        else if (processHandle_)
        {
            TerminateProcess((HANDLE)processHandle_, 0);
        }
#else
        if (pid_ > 0)
            kill(pid_, SIGTERM);
#endif
    }


    void ServerLauncherPanel::Draw(bool* open)
    {
        if (!ImGui::Begin("Server Launcher", open)) { ImGui::End(); return; }

        DrawStatus();
        ImGui::Separator();
        DrawConfig();
        ImGui::Separator();
        DrawLog();

        ImGui::End();
    }

    void ServerLauncherPanel::DrawStatus()
    {
        bool isRunning = running_.load();

        if (isRunning)
        {
            ImGui::TextColored(ui::kColorConnected, "RUNNING");
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.7f, 0.15f, 0.15f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.2f, 0.2f, 1.f));
            if (ImGui::Button("Stop Server"))
            {
                StopServer();
                ctx_.PushToast("Stopping server...", ui::kToastWarning);
            }
            ImGui::PopStyleColor(2);
        }
        else
        {
            if (exitCode_ >= 0)
                ImGui::TextColored(ui::kColorDisconnected, "STOPPED (exit %d)", exitCode_);
            else
                ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.f), "NOT RUNNING");

            ImGui::SameLine();

            bool canLaunch = !serverBinaryPath_.empty();
            if (!canLaunch) ImGui::BeginDisabled();

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.55f, 0.3f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.2f, 0.65f, 0.4f, 1.f));
            if (ImGui::Button("Launch Server"))
            {
                LaunchServer();
                ctx_.PushToast("Launching server...", ui::kToastInfo);
            }
            ImGui::PopStyleColor(2);

            if (!canLaunch)
            {
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::TextColored(ui::kColorError, "Binary not found");
            }
        }

        if (!serverBinaryPath_.empty())
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", serverBinaryPath_.c_str());
        }

        if (!running_.load())
        {
            ImGui::SameLine();
            if (ImGui::SmallButton("Browse..."))
            {
                // Allow user to manually pick a server binary
                // Note: portable-file-dialogs may not be available in all builds
                serverBinaryPath_ = "";  // Reset, user must set manually or build server
            }
        }
    }

    void ServerLauncherPanel::DrawConfig()
    {
        bool isRunning = running_.load();
        if (isRunning) ImGui::BeginDisabled();

        if (ImGui::CollapsingHeader("Server Configuration", ImGuiTreeNodeFlags_DefaultOpen))
        {
            float w = ImGui::CalcItemWidth();

            ImGui::TextDisabled("Network");
            ImGui::SetNextItemWidth(w * 0.6f);
            ImGui::InputText("Host", config_.host, sizeof(config_.host));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(w * 0.25f);
            ImGui::InputInt("HTTP Port", &config_.port, 0);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(w * 0.25f);
            ImGui::InputInt("Feed Port", &config_.feedPort, 0);

            ImGui::Spacing();
            ImGui::TextDisabled("Intervals");
            ImGui::SetNextItemWidth(w * 0.4f);
            ImGui::InputInt("Poll (sec)", &config_.pollInterval, 10);

            ImGui::Spacing();
            ImGui::TextDisabled("Storage");
            ImGui::InputText("Database", config_.dbName, sizeof(config_.dbName));
            ImGui::InputText("Log File", config_.logPath, sizeof(config_.logPath));

            ImGui::Spacing();
            ImGui::TextDisabled("AI (from env if empty)");
            ImGui::InputText("Claude Key", config_.claudeKey, sizeof(config_.claudeKey),
                             config_.claudeKey[0] ? ImGuiInputTextFlags_Password : 0);

            if (ImGui::TreeNode("Command Preview"))
            {
                std::string cmd = BuildCommandLine();
                ImGui::TextWrapped("%s", cmd.c_str());
                if (ImGui::SmallButton("Copy"))
                    ImGui::SetClipboardText(cmd.c_str());
                ImGui::TreePop();
            }
        }

        if (isRunning) ImGui::EndDisabled();
    }

    bool ServerLauncherPanel::PassesLogFilter(const std::string& line) const
    {
        switch (logFilter_)
        {
        case 1: return line.find("[info]") != std::string::npos ||
                       line.find("[launcher]") != std::string::npos;
        case 2: return line.find("[warn") != std::string::npos;
        case 3: return line.find("[error]") != std::string::npos ||
                       line.find("ERROR") != std::string::npos ||
                       line.find("Failed") != std::string::npos;
        case 4: return line.find("[launcher]") != std::string::npos;
        default: return true;
        }
    }

    void ServerLauncherPanel::DrawLog()
    {
        bool open = ImGui::CollapsingHeader("Server Output", ImGuiTreeNodeFlags_DefaultOpen);

        if (open)
        {
            ImGui::SetNextItemWidth(100.f);
            const char* filterLabels[] = {"All", "Info", "Warn", "Error", "Launcher"};
            ImGui::Combo("##LogFilter", &logFilter_, filterLabels, 5);
            ImGui::SameLine();
            if (ImGui::SmallButton("Clear"))
            {
                std::lock_guard<std::mutex> lock(logMutex_);
                logLines_.clear();
            }

            std::lock_guard<std::mutex> lock(logMutex_);

            if (logLines_.empty())
            {
                ImGui::TextDisabled("No output yet.");
                return;
            }

            float logHeight = ImGui::GetContentRegionAvail().y;
            if (logHeight < 60.f) logHeight = 60.f;

            ImGui::BeginChild("##ServerLog", ImVec2(0, logHeight), true);
            for (auto& line : logLines_)
            {
                if (!PassesLogFilter(line)) continue;

                if (line.find("[error]") != std::string::npos ||
                    line.find("ERROR") != std::string::npos ||
                    line.find("Failed") != std::string::npos)
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.3f, 0.3f, 1.f));
                else if (line.find("[warn") != std::string::npos)
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 0.8f, 0.3f, 1.f));
                else if (line.find("[launcher]") != std::string::npos)
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.7f, 1.f, 1.f));
                else
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.75f, 0.8f, 1.f));

                ImGui::TextUnformatted(line.c_str());
                ImGui::PopStyleColor();
            }
            if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20.f)
                ImGui::SetScrollHereY(1.f);
            ImGui::EndChild();
        }
    }

} // namespace eighty
