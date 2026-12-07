#include <AI/ClaudeChat.hpp>
#include <Stopwatch.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <ctime>
#include <chrono>
#include <future>
#include <fstream>
#include <sstream>
#include <array>
#include <cstdio>

namespace eighty
{

    ClaudeChat::ClaudeChat(HttpClient& http, const Config& config)
        : http_(http), config_(config)
    {
        // Load system prompt from instructions file
        std::ifstream f(config_.promptsDir + "instructions.txt");
        if (f.is_open())
        {
            std::ostringstream ss;
            ss << f.rdbuf();
            systemPrompt_ = ss.str();
            spdlog::info("[ClaudeChat] Loaded system prompt ({} chars)", systemPrompt_.size());
        }
        else
            spdlog::warn("[ClaudeChat] No instructions.txt found in '{}'", config_.promptsDir);

        if (config_.apiKey.empty())
            spdlog::info("[ClaudeChat] No API key - running in dry-run mode");
        else
            spdlog::info("[ClaudeChat] Initialized with model '{}'", config_.model);
    }

    ChatResponse ClaudeChat::SendMessage(
        const std::string& message,
        const std::vector<ChatMessage>& history)
    {
        if (config_.useCLI)
            return CallCLI(systemPrompt_, message, history);
        return CallApi(systemPrompt_, message, history);
    }

    ChatResponse ClaudeChat::SendMessageWithSystem(
        const std::string& systemPrompt,
        const std::string& message,
        const std::vector<ChatMessage>& history)
    {
        return CallApi(systemPrompt, message, history);
    }

    ChatResponse ClaudeChat::CallApi(
        const std::string& systemPrompt,
        const std::string& message,
        const std::vector<ChatMessage>& history)
    {
        if (config_.apiKey.empty())
        {
            ChatResponse resp;
            resp.content   = "[dry-run] No API key configured. Set CLAUDE_API_KEY to enable AI chat.";
            resp.timestamp = std::time(nullptr);
            return resp;
        }

        nlohmann::json request;
        request["model"]      = config_.model;
        request["max_tokens"] = config_.maxTokens;

        if (!systemPrompt.empty())
            request["system"] = systemPrompt;

        auto messages = nlohmann::json::array();
        auto trimmed = TrimHistory(history);
        for (auto& msg : trimmed)
            messages.push_back({{"role", msg.role}, {"content", msg.content}});
        // Only append if history doesn't already end with this message
        if (messages.empty() || messages.back()["content"] != message)
            messages.push_back({{"role", "user"}, {"content", message}});
        request["messages"] = messages;

        auto response = http_.Post(
            "https://api.anthropic.com/v1/messages", request.dump(),
            {
                {"x-api-key",         config_.apiKey},
                {"anthropic-version", "2023-06-01"},
                {"content-type",      "application/json"}
            });

        if (!response.Ok())
        {
            ChatResponse resp;
            resp.ok        = false;
            resp.error     = "API call failed: " + std::to_string(response.statusCode) + " " + response.body;
            resp.timestamp = std::time(nullptr);
            spdlog::error("[ClaudeChat] {} | body: {}", resp.error, response.body);
            return resp;
        }

        return ParseResponse(response.body);
    }

    ChatResponse ClaudeChat::CallCLI(
        const std::string& systemPrompt,
        const std::string& message,
        const std::vector<ChatMessage>& history)
    {
        ChatResponse resp;
        resp.timestamp = std::time(nullptr);

        // Build command: claude -p --output-format text
        std::string cmd = "claude -p --output-format text";
        if (!systemPrompt.empty())
        {
            std::string tmpPath = "config/prompts/.cli_system_tmp.txt";
            std::ofstream tmpF(tmpPath, std::ios::binary);
            if (tmpF.is_open())
            {
                tmpF << systemPrompt;
                tmpF.close();
                cmd += " --system-prompt \"" + tmpPath + "\"";
            }
        }

        // Build the full prompt with conversation history.
        // The CLI is stateless, so we include prior turns as context.
        std::string fullMessage;
        auto trimmed = TrimHistory(history);
        if (!trimmed.empty())
        {
            fullMessage += "<conversation_history>\n";
            for (auto& msg : trimmed)
            {
                // Skip the current message if it's already the last in history
                if (&msg == &trimmed.back() && msg.role == "user" && msg.content == message)
                    continue;
                fullMessage += "[" + msg.role + "]: " + msg.content + "\n\n";
            }
            fullMessage += "</conversation_history>\n\n";
        }
        fullMessage += message;

        // Write the message to a temp file as UTF-8 binary (no BOM, no newline
        // translation) and feed it via stdin redirection (<).  The old approach
        // of `type file | cmd` on Windows mangled encoding and sometimes left
        // stdin empty, causing error code 1 from the CLI.
        std::string msgTmpPath = "config/prompts/.cli_input_tmp.txt";
        {
            std::ofstream msgF(msgTmpPath, std::ios::binary);
            if (!msgF.is_open())
            {
                resp.ok = false;
                resp.error = "Failed to write temp input file";
                spdlog::error("[ClaudeChat] {}", resp.error);
                return resp;
            }
            msgF << fullMessage;
        }

        // Use < redirection (direct file-to-stdin, encoding-safe on all platforms)
#ifdef _WIN32
        std::string fullCmd = cmd + " < \"" + msgTmpPath + "\" 2>&1";
        FILE* pipe = _popen(fullCmd.c_str(), "r");
#else
        std::string fullCmd = cmd + " < '" + msgTmpPath + "' 2>&1";
        FILE* pipe = popen(fullCmd.c_str(), "r");
#endif

        if (!pipe)
        {
            resp.ok = false;
            resp.error = "Failed to launch claude CLI";
            spdlog::error("[ClaudeChat] {}", resp.error);
            return resp;
        }

        std::string output;
        std::array<char, 4096> buf;

        // Read CLI output with timeout to prevent indefinite blocking
        auto readFuture = std::async(std::launch::async, [&pipe, &output, &buf]() {
            while (fgets(buf.data(), (int)buf.size(), pipe))
                output += buf.data();
        });

        if (readFuture.wait_for(std::chrono::seconds(config_.cliTimeoutSeconds)) == std::future_status::timeout)
        {
#ifdef _WIN32
            _pclose(pipe);
#else
            pclose(pipe);
#endif
            resp.ok = false;
            resp.error = "Claude CLI timed out after " + std::to_string(config_.cliTimeoutSeconds) + " seconds";
            spdlog::error("[ClaudeChat] {}", resp.error);
            return resp;
        }

#ifdef _WIN32
        int exitCode = _pclose(pipe);
#else
        int exitCode = pclose(pipe);
#endif

        if (exitCode != 0)
        {
            resp.ok = false;
            resp.error = "claude CLI exited with code " + std::to_string(exitCode) + ": " + output;
            spdlog::error("[ClaudeChat] {}", resp.error);
        }
        else
        {
            resp.content = output;
            // Trim trailing whitespace
            while (!resp.content.empty() && (resp.content.back() == '\n' || resp.content.back() == '\r'))
                resp.content.pop_back();
        }

        return resp;
    }

    ChatResponse ClaudeChat::ParseResponse(const std::string& responseBody)
    {
        ChatResponse result;
        result.timestamp = std::time(nullptr);

        try
        {
            auto doc = nlohmann::json::parse(responseBody);

            if (doc.contains("content") && doc["content"].is_array() && !doc["content"].empty())
                result.content = doc["content"][0].value("text", "");

            if (result.content.empty())
            {
                result.ok    = false;
                result.error = "Empty response from Claude";
            }
        }
        catch (const std::exception& e)
        {
            result.ok    = false;
            result.error = std::string("Parse error: ") + e.what();
            spdlog::error("[ClaudeChat] {}", result.error);
        }

        return result;
    }

    void ClaudeChat::SendMessageAsync(
        const std::string& message,
        const std::vector<ChatMessage>& history,
        ThreadRegistry& threads)
    {
        auto historyCopy = history;

        threads.Submit([this, message, historyCopy = std::move(historyCopy)]() {
            Stopwatch sw;
            sw.Start();
            auto result = SendMessage(message, historyCopy);
            sw.Stop();
            result.latencyMs = sw.ElapsedMs();
            spdlog::info("[ClaudeChat] Response in {}", Stopwatch::FormatElapsed(result.latencyMs));
            std::lock_guard<std::mutex> lock(mutex_);
            pending_.push_back(std::move(result));
        });
    }

    std::vector<ChatMessage> ClaudeChat::TrimHistory(const std::vector<ChatMessage>& history) const
    {
        if (config_.maxHistoryMessages <= 0 || (int)history.size() <= config_.maxHistoryMessages)
            return history;
        return std::vector<ChatMessage>(
            history.end() - config_.maxHistoryMessages, history.end());
    }

} // namespace eighty
