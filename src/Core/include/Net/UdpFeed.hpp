#pragma once

#include <enet/enet.h>

#include <string>
#include <vector>
#include <functional>
#include <thread>
#include <atomic>
#include <mutex>
#include <cstdint>
#include <chrono>
#include <unordered_map>

namespace eighty
{

    // Channel assignments
    enum NetChannel : uint8_t
    {
        CHAN_DATA      = 0,  // Unreliable: real-time data packets
        CHAN_RELIABLE  = 1,  // Reliable: heartbeat, control messages
        CHAN_STREAM    = 2,  // Reliable: screen/audio streaming
        NET_CHANNEL_COUNT = 3
    };

    // Message types
    enum class NetMsgType : uint8_t
    {
        Data         = 1,   // Data packet (server -> client)
        Heartbeat    = 2,   // Connection alive (bidirectional)
        Subscribe    = 3,   // Client subscribes to channel/topic
        Unsubscribe  = 4,   // Client unsubscribes
        Identify     = 5,   // Client identifies itself (type + label)
        ChatRequest  = 6,   // Chat message relay (server <-> host client)
        ChatResponse = 7,   // Chat response relay (host client -> server)
        ChatSync     = 8,   // Broadcast: a chat message for all clients to display
        ChatSyncRequest = 9, // Client requests missed chat messages (recovery)
        ScreenFrame  = 10,  // Compressed screen capture frame (JPEG)
        AudioChunk   = 11,  // Audio PCM data chunk
    };

    // Client roles in the 3-tier architecture
    enum class NetClientRole : uint8_t
    {
        UIClient   = 0,  // Display-only, sends user input
        HostClient = 1,  // The operator: runs CLI, processes AI, etc.
    };

    // Binary data packet header (sent unreliable for speed)
    #pragma pack(push, 1)
    struct NetDataPacket
    {
        uint8_t msgType  = (uint8_t)NetMsgType::Data;
        uint8_t topicLen = 0;      // Followed by topic chars + payload
    };

    struct NetDataPayload
    {
        float   value1    = 0.f;
        float   value2    = 0.f;
        float   value3    = 0.f;
        float   value4    = 0.f;
        float   value5    = 0.f;
        int64_t timestamp = 0;
    };

    struct NetHeartbeatPacket
    {
        uint8_t msgType    = (uint8_t)NetMsgType::Heartbeat;
        int64_t serverTime = 0;
    };
    #pragma pack(pop)


    struct FeedData
    {
        std::string topic;
        float       value1    = 0.f;
        float       value2    = 0.f;
        float       value3    = 0.f;
        float       value4    = 0.f;
        float       value5    = 0.f;
        int64_t     timestamp = 0;
    };


    // Info about a connected peer (tracked by FeedServer)
    struct PeerInfo
    {
        std::string     address;            // "1.2.3.4:5678"
        std::string     label;              // Client-supplied label
        NetClientRole   role = NetClientRole::UIClient;
        int64_t         connectedAt = 0;    // unix timestamp
        float           rttMs = 0.f;        // last measured RTT
    };

    struct NetFeedConfig
    {
        uint16_t port       = 8100;
        int      maxClients = 8;
    };


    enum class NetState
    {
        Offline,
        Connecting,
        Connected,
        Disconnected,
    };

    inline const char* NetStateToString(NetState s)
    {
        switch (s)
        {
        case NetState::Offline:      return "Offline";
        case NetState::Connecting:   return "Connecting";
        case NetState::Connected:    return "Connected";
        case NetState::Disconnected: return "Disconnected";
        }
        return "Unknown";
    }


    // A single chat message stored in the server's replay log
    struct ChatLogEntry
    {
        uint32_t             seq = 0;
        std::vector<uint8_t> packet;  // full ChatSync wire packet (ready to send)
    };

    class FeedServer
    {
    public:
        // Callback when a chat request arrives (from UI client via relay)
        using ChatRelayCallback = std::function<void(uint32_t requestId,
                                                     const std::string& message,
                                                     const std::string& systemPrompt)>;

        FeedServer();
        explicit FeedServer(const NetFeedConfig& config);
        ~FeedServer();

        void Start();
        void Stop();
        bool IsRunning() const { return running_.load(); }

        void Poll();

        void BroadcastData(const std::string& topic, const NetDataPayload& data);

        int GetClientCount() const {
            std::lock_guard<std::mutex> lock(peersMutex_);
            return static_cast<int>(peers_.size());
        }

        // Get info about all connected peers
        std::vector<PeerInfo> GetConnectedClients() const;

        // Check if a host client is connected (for relay mode)
        bool HasHostClient() const;

        // Send a chat request to the host client for processing.
        // Returns a request ID. The host client will reply with ChatResponse.
        // Returns 0 if no host client is connected.
        uint32_t RelayChatToHost(const std::string& message, const std::string& systemPrompt);

        // Set callback for when host client sends back a chat response
        void SetChatResponseCallback(std::function<void(uint32_t requestId,
                                                        const std::string& content,
                                                        bool ok)> cb);

        // Broadcast a chat message (user or assistant) to all connected clients
        void BroadcastChat(const std::string& role, const std::string& content, int64_t timestamp);

        // Broadcast raw pre-built packet to all clients on CHAN_STREAM.
        // Used for screen frames and audio chunks (already serialized by CaptureStream).
        // NOTE: Call only from the Poll() thread — ENet is not thread-safe.
        void BroadcastStreamPacket(const uint8_t* data, size_t len);

        // Thread-safe: queue a stream packet from any thread. Flushed during Poll().
        void QueueStreamPacket(const uint8_t* data, size_t len);

    private:
        void HandleConnect(ENetPeer* peer);
        void HandleDisconnect(ENetPeer* peer);
        void HandlePacket(ENetPeer* peer, ENetPacket* packet);
        void HandleIdentify(ENetPeer* peer, ENetPacket* packet);
        void HandleChatResponse(ENetPeer* peer, ENetPacket* packet);
        void HandleChatSyncRequest(ENetPeer* peer, ENetPacket* packet);

        // Store a ChatSync packet in the replay log (assigns sequence number)
        uint32_t LogChatMessage(const uint8_t* data, size_t len);

        NetFeedConfig       config_;
        ENetHost*           host_ = nullptr;
        std::atomic<bool>   running_{false};

        mutable std::mutex              peersMutex_;
        std::unordered_map<ENetPeer*, PeerInfo> peers_;
        ENetPeer*                       hostClient_ = nullptr;
        uint32_t                        nextRequestId_ = 1;

        mutable std::mutex chatResponseMutex_;
        std::function<void(uint32_t, const std::string&, bool)> chatResponseCallback_;

        // Thread-safe stream packet queue (enqueued from any thread, flushed in Poll)
        mutable std::mutex                     streamQueueMutex_;
        std::vector<std::vector<uint8_t>>      streamQueue_;

        // Thread-safe reliable packet queue (chat relay, broadcast — flushed in Poll)
        struct ServerQueuedPacket
        {
            std::vector<uint8_t> data;
            bool  toHostOnly = false;  // true = send to hostClient_, false = broadcast
        };
        mutable std::mutex                     reliableQueueMutex_;
        std::vector<ServerQueuedPacket>        reliableQueue_;

        // Chat replay log — ring buffer of recent chat messages for recovery
        static constexpr size_t kChatLogCapacity = 500;
        mutable std::mutex                     chatLogMutex_;
        std::vector<ChatLogEntry>              chatLog_;
        uint32_t                               chatLogSeq_ = 0;

        // Traffic stats (logged every 10s)
        struct TrafficStats
        {
            uint64_t rxPackets = 0;
            uint64_t rxBytes   = 0;
            uint64_t txPackets = 0;
            uint64_t txBytes   = 0;
            uint64_t streamFramesRelayed = 0;
            uint64_t streamBytesRelayed  = 0;
            uint64_t audioChunksRelayed  = 0;
            uint64_t audioBytesRelayed   = 0;
        };
        TrafficStats stats_;
        std::chrono::steady_clock::time_point statsLastLog_;
        void LogTrafficStats();
    };


    class FeedClient
    {
    public:
        using DataCallback = std::function<void(const FeedData&)>;
        // Chat request handler: called on host client when server relays a chat request
        using ChatRequestCallback = std::function<void(uint32_t requestId,
                                                       const std::string& message,
                                                       const std::string& systemPrompt)>;
        // Chat sync: received when any chat message is broadcast to all clients
        // seq = server-assigned sequence number for gap detection
        using ChatSyncCallback = std::function<void(uint32_t seq,
                                                    const std::string& role,
                                                    const std::string& content,
                                                    int64_t timestamp)>;
        // Stream: raw binary packet (ScreenFrame or AudioChunk) from server
        using StreamPacketCallback = std::function<void(const uint8_t* data, size_t len)>;

        FeedClient();
        explicit FeedClient(const NetFeedConfig& config);
        ~FeedClient();

        void Connect(const std::string& host, uint16_t port = 0);
        void Disconnect();

        // Identify this client to the server (call after connect)
        void SetIdentity(NetClientRole role, const std::string& label);

        NetState GetState() const { return state_.load(); }
        bool IsConnected() const { return state_.load() == NetState::Connected; }
        float GetLatencyMs() const { return latencyMs_.load(); }
        float GetPacketLoss() const { return packetLoss_.load(); }

        FeedData GetLatest(const std::string& topic) const;
        float GetLatestValue(const std::string& topic) const;

        void SetDataCallback(DataCallback cb);
        void SetChatRequestCallback(ChatRequestCallback cb);
        void SetChatSyncCallback(ChatSyncCallback cb);
        void SetStreamPacketCallback(StreamPacketCallback cb);
        float GetTimeSinceLastHeartbeat() const;
        int GetReconnectAttempts() const { return reconnectAttempts_; }

        // Send a chat response back to the server (host client only)
        void SendChatResponse(uint32_t requestId, const std::string& content, bool ok);

        // Broadcast a chat message to all other clients via server relay.
        // Thread-safe. The server rebroadcasts to all peers except the sender.
        void SendChatSync(const std::string& role, const std::string& content, int64_t timestamp);

        // Request missed chat messages from the server (recovery after reconnect).
        // Thread-safe. The server replays all messages with seq > lastSeq.
        void RequestChatSync(uint32_t lastSeq);

        // Last received chat sync sequence number (for recovery)
        uint32_t GetLastSyncSeq() const { return lastSyncSeq_.load(); }

        // Queue a raw stream packet to send to the server (host client only, for relay).
        // Thread-safe: can be called from any thread; queued and sent on the network thread.
        void SendStreamPacket(const uint8_t* data, size_t len);
        void SendStreamPacket(std::vector<uint8_t>&& data);

    private:
        void NetworkLoop(std::string hostAddr, uint16_t port);
        void HandlePacket(ENetPacket* packet);
        void AttemptReconnect();
        void CleanupConnection();
        void SendIdentity();
        void FlushSendQueue();  // drain queued packets on network thread

        NetFeedConfig       config_;
        ENetHost*           host_ = nullptr;
        ENetPeer*           server_ = nullptr;
        std::thread         thread_;
        std::atomic<bool>   running_{false};
        std::atomic<NetState> state_{NetState::Offline};
        std::atomic<float>  latencyMs_{-1.f};
        std::atomic<float>  packetLoss_{0.f};

        // Atomic ms since epoch — safe to read from UI thread, written on net thread
        std::atomic<int64_t> lastHeartbeatMs_{0};
        std::chrono::steady_clock::time_point lastHeartbeatSent_;
        std::chrono::steady_clock::time_point connectStart_;

        mutable std::mutex                          dataMutex_;
        std::unordered_map<std::string, FeedData>   latestData_;

        mutable std::mutex  callbackMutex_;
        DataCallback        callback_;
        ChatRequestCallback   chatRequestCallback_;
        ChatSyncCallback      chatSyncCallback_;
        StreamPacketCallback  streamPacketCallback_;

        // Identity info — guarded by identityMutex_ (set from UI, read from net thread)
        mutable std::mutex  identityMutex_;
        NetClientRole       role_ = NetClientRole::UIClient;
        std::string         identityLabel_ = "Client";
        std::atomic<bool>   identitySent_{false};

        // Outbound packet queue (thread-safe enqueue, drained on net thread)
        struct QueuedPacket
        {
            std::vector<uint8_t> data;
            uint8_t  channel = CHAN_STREAM;
            uint32_t flags   = ENET_PACKET_FLAG_UNSEQUENCED;
        };
        mutable std::mutex              sendQueueMutex_;
        std::vector<QueuedPacket>       sendQueue_;
        void DropOldVideoFromSendQueue();  // must be called under sendQueueMutex_

        static constexpr double kConnectTimeoutSec   = 5.0;
        static constexpr double kReconnectDelaySec   = 5.0;
        static constexpr double kHeartbeatTimeoutSec = 10.0;

        std::string savedHost_;
        uint16_t    savedPort_ = 0;
        std::atomic<int>    reconnectAttempts_{0};

        // Chat sync recovery: last received sequence number
        std::atomic<uint32_t> lastSyncSeq_{0};
    };

} // namespace eighty
