#include <Net/UdpFeed.hpp>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstring>
#include <ctime>

namespace eighty
{

    static struct ENetGlobalInit
    {
        ENetGlobalInit()
        {
            if (enet_initialize() != 0)
                spdlog::error("[Net] enet_initialize() failed");
        }
        ~ENetGlobalInit() { enet_deinitialize(); }
    } s_enetInit;

    // ================================================================
    // FeedServer
    // ================================================================

    FeedServer::FeedServer()
        : FeedServer(NetFeedConfig{})
    {}

    FeedServer::FeedServer(const NetFeedConfig& config)
        : config_(config)
    {}

    FeedServer::~FeedServer()
    {
        Stop();
    }

    void FeedServer::Start()
    {
        if (running_.load()) return;

        ENetAddress address;
        address.host = ENET_HOST_ANY;
        address.port = config_.port;

        host_ = enet_host_create(&address, config_.maxClients, NET_CHANNEL_COUNT, 0, 0);
        if (!host_)
        {
            spdlog::error("[FeedServer] Failed to create ENet host on port {}", config_.port);
            return;
        }

        running_ = true;
        spdlog::info("[FeedServer] Listening on port {}", config_.port);
    }

    void FeedServer::Stop()
    {
        running_ = false;
        {
            std::lock_guard<std::mutex> lock(peersMutex_);
            // Gracefully disconnect all peers before destroying host
            for (auto& [peer, info] : peers_)
                enet_peer_disconnect_now(peer, 0);
            peers_.clear();
            hostClient_ = nullptr;
        }
        if (host_)
        {
            enet_host_destroy(host_);
            host_ = nullptr;
        }
    }

    void FeedServer::Poll()
    {
        if (!host_) return;

        // First call: allow up to 1ms wait for incoming data (avoids busy-spin
        // when idle, but wakes immediately when a packet arrives).
        // Subsequent calls: drain all pending events without blocking (timeout=0).
        ENetEvent event;
        enet_uint32 timeout = 1;
        while (enet_host_service(host_, &event, timeout) > 0)
        {
            timeout = 0;  // drain remaining events without waiting
            switch (event.type)
            {
            case ENET_EVENT_TYPE_CONNECT:
                HandleConnect(event.peer);
                break;
            case ENET_EVENT_TYPE_DISCONNECT:
                HandleDisconnect(event.peer);
                break;
            case ENET_EVENT_TYPE_RECEIVE:
                HandlePacket(event.peer, event.packet);
                enet_packet_destroy(event.packet);
                break;
            default:
                break;
            }
        }

        // Drain stream packets queued from other threads (async encode, etc.)
        {
            std::vector<std::vector<uint8_t>> batch;
            {
                std::lock_guard<std::mutex> lock(streamQueueMutex_);
                if (!streamQueue_.empty())
                    batch.swap(streamQueue_);
            }
            for (auto& pktData : batch)
            {
                ENetPacket* pkt = enet_packet_create(
                    pktData.data(), pktData.size(), ENET_PACKET_FLAG_UNSEQUENCED);
                enet_host_broadcast(host_, CHAN_STREAM, pkt);
                stats_.txPackets++;
                stats_.txBytes += pktData.size();
                stats_.streamFramesRelayed++;
                stats_.streamBytesRelayed += pktData.size();
            }
            if (!batch.empty())
                enet_host_flush(host_);
        }

        // Drain reliable packets queued from other threads (chat relay, broadcast)
        {
            std::vector<ServerQueuedPacket> batch;
            {
                std::lock_guard<std::mutex> lock(reliableQueueMutex_);
                if (!reliableQueue_.empty())
                    batch.swap(reliableQueue_);
            }
            for (auto& qp : batch)
            {
                ENetPacket* pkt = enet_packet_create(
                    qp.data.data(), qp.data.size(), ENET_PACKET_FLAG_RELIABLE);
                if (qp.toHostOnly)
                {
                    std::lock_guard<std::mutex> lock(peersMutex_);
                    if (hostClient_)
                    {
                        enet_peer_send(hostClient_, CHAN_RELIABLE, pkt);
                        stats_.txPackets++;
                        stats_.txBytes += qp.data.size();
                    }
                    else
                        enet_packet_destroy(pkt);
                }
                else
                {
                    enet_host_broadcast(host_, CHAN_RELIABLE, pkt);
                    stats_.txPackets++;
                    stats_.txBytes += qp.data.size();
                }
            }
        }

        // Flush any packets queued by relay handlers during this poll cycle
        enet_host_flush(host_);

        // Periodic traffic stats
        LogTrafficStats();
    }

    void FeedServer::LogTrafficStats()
    {
        auto now = std::chrono::steady_clock::now();
        if (statsLastLog_.time_since_epoch().count() == 0)
        {
            statsLastLog_ = now;
            return;
        }
        float elapsed = std::chrono::duration<float>(now - statsLastLog_).count();
        if (elapsed < 10.f) return;
        statsLastLog_ = now;

        int clients = 0;
        {
            std::lock_guard<std::mutex> lock(peersMutex_);
            clients = static_cast<int>(peers_.size());
        }

        auto& s = stats_;

        if (clients == 0)
        {
            s = TrafficStats{};
            return;
        }
        float rxKBs = (s.rxBytes / 1024.f) / elapsed;
        float txKBs = (s.txBytes / 1024.f) / elapsed;
        float streamKBs = (s.streamBytesRelayed / 1024.f) / elapsed;
        float audioKBs = (s.audioBytesRelayed / 1024.f) / elapsed;

        spdlog::info("[FeedServer] 10s stats: {} clients | rx: {} pkts {:.1f} KB/s | tx: {} pkts {:.1f} KB/s | video: {} frames {:.1f} KB/s | audio: {} chunks {:.1f} KB/s",
                     clients, s.rxPackets, rxKBs, s.txPackets, txKBs,
                     s.streamFramesRelayed, streamKBs, s.audioChunksRelayed, audioKBs);

        s = TrafficStats{};  // reset for next interval
    }

    void FeedServer::HandleConnect(ENetPeer* peer)
    {
        char ip[64];
        enet_address_get_host_ip(&peer->address, ip, sizeof(ip));

        PeerInfo info;
        info.address = std::string(ip) + ":" + std::to_string(peer->address.port);
        info.connectedAt = std::time(nullptr);
        info.role = NetClientRole::UIClient;  // default until Identify received

        int total;
        {
            std::lock_guard<std::mutex> lock(peersMutex_);
            peers_[peer] = info;
            total = static_cast<int>(peers_.size());
        }

        spdlog::info("[FeedServer] Client connected from {} (total: {})",
                     info.address, total);
    }

    void FeedServer::HandleDisconnect(ENetPeer* peer)
    {
        int total;
        {
            std::lock_guard<std::mutex> lock(peersMutex_);
            auto it = peers_.find(peer);
            if (it != peers_.end())
            {
                if (it->second.role == NetClientRole::HostClient && hostClient_ == peer)
                    hostClient_ = nullptr;
                peers_.erase(it);
            }
            total = static_cast<int>(peers_.size());
        }
        spdlog::info("[FeedServer] Client disconnected (total: {})", total);
    }

    void FeedServer::HandleIdentify(ENetPeer* peer, ENetPacket* packet)
    {
        // Format: [msgType:1][role:1][labelLen:1][label:N]
        if (packet->dataLength < 3) return;

        auto role = static_cast<NetClientRole>(packet->data[1]);
        uint8_t labelLen = packet->data[2];
        std::string label;
        if (packet->dataLength >= 3u + labelLen)
            label.assign(reinterpret_cast<const char*>(packet->data + 3), labelLen);

        {
            std::lock_guard<std::mutex> lock(peersMutex_);
            auto it = peers_.find(peer);
            if (it != peers_.end())
            {
                it->second.role = role;
                it->second.label = label;
                if (role == NetClientRole::HostClient)
                    hostClient_ = peer;
            }
        }
        spdlog::info("[FeedServer] Client identified as {} ({})",
                     role == NetClientRole::HostClient ? "HostClient" : "UIClient", label);
    }

    void FeedServer::HandleChatResponse(ENetPeer* /*peer*/, ENetPacket* packet)
    {
        // Format: [msgType:1][requestId:4][ok:1][contentLen:4][content:N]
        if (packet->dataLength < 10) return;

        uint32_t requestId;
        memcpy(&requestId, packet->data + 1, 4);
        bool ok = packet->data[5] != 0;
        uint32_t contentLen;
        memcpy(&contentLen, packet->data + 6, 4);

        std::string content;
        if (packet->dataLength >= 10 + contentLen)
            content.assign(reinterpret_cast<const char*>(packet->data + 10), contentLen);

        std::lock_guard<std::mutex> lock(chatResponseMutex_);
        if (chatResponseCallback_)
            chatResponseCallback_(requestId, content, ok);
    }

    void FeedServer::HandleChatSyncRequest(ENetPeer* peer, ENetPacket* packet)
    {
        // Format: [msgType:1][lastSeq:4]
        if (packet->dataLength < 5) return;

        uint32_t lastSeq;
        memcpy(&lastSeq, packet->data + 1, 4);

        // Collect messages to replay under lock
        std::vector<std::vector<uint8_t>> toReplay;
        {
            std::lock_guard<std::mutex> lock(chatLogMutex_);
            if (chatLog_.empty() || lastSeq >= chatLogSeq_)
                return;  // nothing to replay

            // Find the oldest seq we still have
            uint32_t oldestSeq = chatLog_.front().seq;
            // If the ring buffer has wrapped, the front may not be the oldest
            if (chatLog_.size() == kChatLogCapacity)
            {
                // Ring buffer: oldest is at (chatLogSeq_ % capacity)
                size_t oldestIdx = chatLogSeq_ % kChatLogCapacity;
                oldestSeq = chatLog_[oldestIdx].seq;
            }

            uint32_t startSeq = std::max(lastSeq + 1, oldestSeq);

            for (auto& entry : chatLog_)
            {
                if (entry.seq >= startSeq && entry.seq <= chatLogSeq_)
                    toReplay.push_back(entry.packet);
            }
        }

        // Sort by seq to ensure correct order
        std::sort(toReplay.begin(), toReplay.end(),
            [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
            {
                uint32_t seqA = 0, seqB = 0;
                if (a.size() >= 5) memcpy(&seqA, a.data() + 1, 4);
                if (b.size() >= 5) memcpy(&seqB, b.data() + 1, 4);
                return seqA < seqB;
            });

        // Send each message to the requesting peer
        for (auto& pktData : toReplay)
        {
            ENetPacket* pkt = enet_packet_create(
                pktData.data(), pktData.size(), ENET_PACKET_FLAG_RELIABLE);
            enet_peer_send(peer, CHAN_RELIABLE, pkt);
        }

        if (!toReplay.empty())
        {
            spdlog::info("[FeedServer] Replayed {} chat messages (seq {} -> {}) to peer",
                         toReplay.size(), lastSeq + 1, chatLogSeq_);
        }
    }

    void FeedServer::HandlePacket(ENetPeer* peer, ENetPacket* packet)
    {
        if (packet->dataLength < 1) return;

        stats_.rxPackets++;
        stats_.rxBytes += packet->dataLength;

        auto msgType = static_cast<NetMsgType>(packet->data[0]);

        switch (msgType)
        {
        case NetMsgType::Heartbeat:
        {
            ENetPacket* reply = enet_packet_create(
                packet->data, packet->dataLength, ENET_PACKET_FLAG_RELIABLE);
            enet_peer_send(peer, CHAN_RELIABLE, reply);
            stats_.txPackets++;
            stats_.txBytes += packet->dataLength;

            // Update RTT for this peer
            if (packet->dataLength >= sizeof(NetHeartbeatPacket))
            {
                std::lock_guard<std::mutex> lock(peersMutex_);
                auto it = peers_.find(peer);
                if (it != peers_.end())
                    it->second.rttMs = static_cast<float>(peer->roundTripTime);
            }
            break;
        }
        case NetMsgType::Identify:
            HandleIdentify(peer, packet);
            break;
        case NetMsgType::ChatResponse:
            HandleChatResponse(peer, packet);
            break;
        case NetMsgType::ChatSync:
        {
            // Relay: any client sends a chat sync, server assigns a seq number,
            // stores in replay log, and rebroadcasts to all other peers.
            if (packet->dataLength < 5) break;  // need at least msgType + seq

            // Build a copy with server-assigned sequence number
            std::vector<uint8_t> pktCopy(packet->data, packet->data + packet->dataLength);

            // If incoming packet uses old format (no seq field), inject one.
            // New format: [msgType:1][seq:4][timestamp:8][...]
            // Old format: [msgType:1][timestamp:8][...]
            // We detect old format by checking if the packet is 4 bytes shorter than expected.
            // For simplicity, we always assign the seq in the copy.
            uint32_t seq = LogChatMessage(pktCopy.data(), pktCopy.size());
            memcpy(pktCopy.data() + 1, &seq, 4);

            // Snapshot peer list under lock, send outside lock.
            std::vector<ENetPeer*> targets;
            {
                std::lock_guard<std::mutex> lock(peersMutex_);
                targets.reserve(peers_.size());
                for (auto& [p, info] : peers_)
                {
                    if (p != peer)
                        targets.push_back(p);
                }
            }
            for (auto* t : targets)
            {
                ENetPacket* fwd = enet_packet_create(
                    pktCopy.data(), pktCopy.size(), ENET_PACKET_FLAG_RELIABLE);
                enet_peer_send(t, CHAN_RELIABLE, fwd);
                stats_.txPackets++;
                stats_.txBytes += pktCopy.size();
            }
            break;
        }
        case NetMsgType::ChatSyncRequest:
        {
            HandleChatSyncRequest(peer, packet);
            break;
        }
        case NetMsgType::ScreenFrame:
        case NetMsgType::AudioChunk:
        {
            // Relay: host client sends stream data, server rebroadcasts to all UI clients.
            // Snapshot peer list under lock, then send outside lock to minimize contention.
            ENetPeer* hostPeer = nullptr;
            std::vector<ENetPeer*> targets;
            {
                std::lock_guard<std::mutex> lock(peersMutex_);
                hostPeer = hostClient_;
                if (peer == hostPeer)
                {
                    targets.reserve(peers_.size());
                    for (auto& [p, info] : peers_)
                    {
                        if (p != peer)
                            targets.push_back(p);
                    }
                }
            }
            for (auto* t : targets)
            {
                ENetPacket* fwd = enet_packet_create(
                    packet->data, packet->dataLength, ENET_PACKET_FLAG_UNSEQUENCED);
                enet_peer_send(t, CHAN_STREAM, fwd);
                stats_.txPackets++;
                stats_.txBytes += packet->dataLength;
            }
            if (!targets.empty())
            {
                // Flush immediately so relayed frames aren't stuck until next Poll() cycle
                enet_host_flush(host_);

                if (msgType == NetMsgType::AudioChunk)
                {
                    stats_.audioChunksRelayed++;
                    stats_.audioBytesRelayed += packet->dataLength;
                }
                else
                {
                    stats_.streamFramesRelayed++;
                    stats_.streamBytesRelayed += packet->dataLength;
                }
            }
            break;
        }
        default:
            break;
        }
    }

    std::vector<PeerInfo> FeedServer::GetConnectedClients() const
    {
        std::lock_guard<std::mutex> lock(peersMutex_);
        std::vector<PeerInfo> result;
        result.reserve(peers_.size());
        for (auto& [peer, info] : peers_)
            result.push_back(info);
        return result;
    }

    bool FeedServer::HasHostClient() const
    {
        std::lock_guard<std::mutex> lock(peersMutex_);
        return hostClient_ != nullptr;
    }

    uint32_t FeedServer::RelayChatToHost(const std::string& message, const std::string& systemPrompt)
    {
        // Check host client under peersMutex_, but DON'T call enet_peer_send here
        // — this may be called from an HTTP handler thread and ENet is not thread-safe.
        // Instead, queue the packet for delivery during Poll().
        uint32_t reqId;
        {
            std::lock_guard<std::mutex> lock(peersMutex_);
            if (!hostClient_ || !host_) return 0;
            reqId = nextRequestId_++;
        }

        // Format: [msgType:1][requestId:4][msgLen:4][msg:N][sysLen:4][sys:N]
        uint32_t msgLen = static_cast<uint32_t>(message.size());
        uint32_t sysLen = static_cast<uint32_t>(systemPrompt.size());
        size_t totalSize = 1 + 4 + 4 + msgLen + 4 + sysLen;

        std::vector<uint8_t> buf(totalSize);
        uint8_t* ptr = buf.data();
        *ptr++ = static_cast<uint8_t>(NetMsgType::ChatRequest);
        memcpy(ptr, &reqId, 4); ptr += 4;
        memcpy(ptr, &msgLen, 4); ptr += 4;
        memcpy(ptr, message.data(), msgLen); ptr += msgLen;
        memcpy(ptr, &sysLen, 4); ptr += 4;
        memcpy(ptr, systemPrompt.data(), sysLen);

        // Queue for delivery on Poll() thread (thread-safe)
        {
            std::lock_guard<std::mutex> lock(reliableQueueMutex_);
            reliableQueue_.push_back({std::move(buf), /*toHostOnly=*/true});
        }

        return reqId;
    }

    void FeedServer::SetChatResponseCallback(std::function<void(uint32_t, const std::string&, bool)> cb)
    {
        std::lock_guard<std::mutex> lock(chatResponseMutex_);
        chatResponseCallback_ = std::move(cb);
    }

    uint32_t FeedServer::LogChatMessage(const uint8_t* data, size_t len)
    {
        std::lock_guard<std::mutex> lock(chatLogMutex_);
        uint32_t seq = ++chatLogSeq_;

        ChatLogEntry entry;
        entry.seq = seq;
        entry.packet.assign(data, data + len);

        // Overwrite the seq field inside the stored packet (offset 1)
        if (entry.packet.size() >= 5)
            memcpy(entry.packet.data() + 1, &seq, 4);

        if (chatLog_.size() < kChatLogCapacity)
            chatLog_.push_back(std::move(entry));
        else
        {
            // Ring buffer: overwrite oldest
            size_t idx = (seq - 1) % kChatLogCapacity;
            chatLog_[idx] = std::move(entry);
        }
        return seq;
    }

    void FeedServer::BroadcastChat(const std::string& role, const std::string& content, int64_t timestamp)
    {
        if (!host_ || GetClientCount() == 0) return;

        // Format: [msgType:1][seq:4][timestamp:8][roleLen:1][role:N][contentLen:4][content:N]
        uint8_t roleLen = static_cast<uint8_t>(std::min(role.size(), size_t(255)));
        uint32_t contentLen = static_cast<uint32_t>(content.size());
        size_t totalSize = 1 + 4 + 8 + 1 + roleLen + 4 + contentLen;

        std::vector<uint8_t> buf(totalSize);
        uint8_t* ptr = buf.data();
        *ptr++ = static_cast<uint8_t>(NetMsgType::ChatSync);
        uint32_t seqPlaceholder = 0;
        memcpy(ptr, &seqPlaceholder, 4); ptr += 4;  // will be overwritten by LogChatMessage
        memcpy(ptr, &timestamp, 8); ptr += 8;
        *ptr++ = roleLen;
        memcpy(ptr, role.data(), roleLen); ptr += roleLen;
        memcpy(ptr, &contentLen, 4); ptr += 4;
        memcpy(ptr, content.data(), contentLen);

        // Assign sequence number and store in replay log
        uint32_t seq = LogChatMessage(buf.data(), buf.size());
        memcpy(buf.data() + 1, &seq, 4);

        // Queue for delivery on Poll() thread (thread-safe — may be called from HTTP handler)
        {
            std::lock_guard<std::mutex> lock(reliableQueueMutex_);
            reliableQueue_.push_back({std::move(buf), /*toHostOnly=*/false});
        }
    }

    void FeedServer::BroadcastStreamPacket(const uint8_t* data, size_t len)
    {
        if (!host_ || !data || len == 0) return;

        ENetPacket* pkt = enet_packet_create(data, len, ENET_PACKET_FLAG_UNSEQUENCED);
        enet_host_broadcast(host_, CHAN_STREAM, pkt);

        // Flush immediately so frames aren't stuck until the next Poll() cycle
        enet_host_flush(host_);
    }

    void FeedServer::QueueStreamPacket(const uint8_t* data, size_t len)
    {
        if (!data || len == 0) return;
        std::lock_guard<std::mutex> lock(streamQueueMutex_);
        // Drop old video frames from the queue — only the latest matters.
        // Audio chunks are tiny and kept.
        if (len >= 1 && static_cast<NetMsgType>(data[0]) == NetMsgType::ScreenFrame)
        {
            for (auto it = streamQueue_.begin(); it != streamQueue_.end(); )
            {
                if (!it->empty() && static_cast<NetMsgType>((*it)[0]) == NetMsgType::ScreenFrame)
                    it = streamQueue_.erase(it);
                else
                    ++it;
            }
        }
        streamQueue_.emplace_back(data, data + len);
    }

    void FeedServer::BroadcastData(const std::string& topic, const NetDataPayload& data)
    {
        if (!host_ || GetClientCount() == 0) return;

        uint8_t topicLen = static_cast<uint8_t>(std::min(topic.size(), size_t(255)));
        size_t packetSize = sizeof(NetDataPacket) + topicLen + sizeof(NetDataPayload);

        std::vector<uint8_t> buf(packetSize);
        uint8_t* ptr = buf.data();

        NetDataPacket hdr;
        hdr.topicLen = topicLen;
        memcpy(ptr, &hdr, sizeof(hdr));
        ptr += sizeof(hdr);

        memcpy(ptr, topic.c_str(), topicLen);
        ptr += topicLen;

        memcpy(ptr, &data, sizeof(data));

        ENetPacket* packet = enet_packet_create(
            buf.data(), buf.size(), ENET_PACKET_FLAG_UNSEQUENCED);
        enet_host_broadcast(host_, CHAN_DATA, packet);
    }

    // ================================================================
    // FeedClient
    // ================================================================

    FeedClient::FeedClient()
        : FeedClient(NetFeedConfig{})
    {}

    FeedClient::FeedClient(const NetFeedConfig& config)
        : config_(config)
    {
        lastHeartbeatMs_ = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        lastHeartbeatSent_ = std::chrono::steady_clock::now();
    }

    FeedClient::~FeedClient()
    {
        Disconnect();
    }

    void FeedClient::Connect(const std::string& hostAddr, uint16_t port)
    {
        if (running_.load()) return;

        uint16_t resolvedPort = port > 0 ? port : config_.port;
        savedHost_ = hostAddr;
        savedPort_ = resolvedPort;
        reconnectAttempts_ = 0;

        state_ = NetState::Connecting;
        connectStart_ = std::chrono::steady_clock::now();
        running_ = true;

        thread_ = std::thread(&FeedClient::NetworkLoop, this, hostAddr, resolvedPort);
        spdlog::info("[FeedClient] Connecting to {}:{}", hostAddr, resolvedPort);
    }

    void FeedClient::Disconnect()
    {
        running_ = false;
        if (thread_.joinable())
            thread_.join();

        CleanupConnection();
        state_ = NetState::Offline;
        reconnectAttempts_ = 0;
    }

    void FeedClient::SetDataCallback(DataCallback cb)
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        callback_ = std::move(cb);
    }

    void FeedClient::SetChatRequestCallback(ChatRequestCallback cb)
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        chatRequestCallback_ = std::move(cb);
    }

    void FeedClient::SetChatSyncCallback(ChatSyncCallback cb)
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        chatSyncCallback_ = std::move(cb);
    }

    void FeedClient::SetStreamPacketCallback(StreamPacketCallback cb)
    {
        std::lock_guard<std::mutex> lock(callbackMutex_);
        streamPacketCallback_ = std::move(cb);
    }

    void FeedClient::SetIdentity(NetClientRole role, const std::string& label)
    {
        std::lock_guard<std::mutex> lock(identityMutex_);
        role_ = role;
        identityLabel_ = label;
        identitySent_ = false;
        // Don't call SendIdentity here — ENet is not thread-safe.
        // NetworkLoop will call SendIdentity when it sees identitySent_==false.
    }

    void FeedClient::SendIdentity()
    {
        std::lock_guard<std::mutex> lock(identityMutex_);
        if (!server_ || identitySent_) return;

        uint8_t labelLen = static_cast<uint8_t>(std::min(identityLabel_.size(), size_t(255)));
        size_t totalSize = 3 + labelLen;
        std::vector<uint8_t> buf(totalSize);
        buf[0] = static_cast<uint8_t>(NetMsgType::Identify);
        buf[1] = static_cast<uint8_t>(role_);
        buf[2] = labelLen;
        memcpy(buf.data() + 3, identityLabel_.data(), labelLen);

        ENetPacket* pkt = enet_packet_create(buf.data(), buf.size(), ENET_PACKET_FLAG_RELIABLE);
        enet_peer_send(server_, CHAN_RELIABLE, pkt);
        identitySent_ = true;
    }

    void FeedClient::SendChatResponse(uint32_t requestId, const std::string& content, bool ok)
    {
        // Thread-safe: queue the packet; it will be sent on the network thread.
        // Previously called enet_peer_send directly — ENet is NOT thread-safe.
        uint32_t contentLen = static_cast<uint32_t>(content.size());
        size_t totalSize = 1 + 4 + 1 + 4 + contentLen;
        std::vector<uint8_t> buf(totalSize);
        uint8_t* ptr = buf.data();
        *ptr++ = static_cast<uint8_t>(NetMsgType::ChatResponse);
        memcpy(ptr, &requestId, 4); ptr += 4;
        *ptr++ = ok ? 1 : 0;
        memcpy(ptr, &contentLen, 4); ptr += 4;
        memcpy(ptr, content.data(), contentLen);

        std::lock_guard<std::mutex> lock(sendQueueMutex_);
        sendQueue_.push_back({std::move(buf), CHAN_RELIABLE, ENET_PACKET_FLAG_RELIABLE});
    }

    void FeedClient::SendChatSync(const std::string& role, const std::string& content, int64_t timestamp)
    {
        // Thread-safe: queue the packet; it will be sent on the network thread.
        // Format: [msgType:1][seq:4][timestamp:8][roleLen:1][role:N][contentLen:4][content:N]
        // Client sends seq=0; server assigns the real sequence number before relay.
        uint8_t roleLen = static_cast<uint8_t>(std::min(role.size(), size_t(255)));
        uint32_t contentLen = static_cast<uint32_t>(content.size());
        size_t totalSize = 1 + 4 + 8 + 1 + roleLen + 4 + contentLen;

        std::vector<uint8_t> buf(totalSize);
        uint8_t* ptr = buf.data();
        *ptr++ = static_cast<uint8_t>(NetMsgType::ChatSync);
        uint32_t seqZero = 0;
        memcpy(ptr, &seqZero, 4); ptr += 4;
        memcpy(ptr, &timestamp, 8); ptr += 8;
        *ptr++ = roleLen;
        memcpy(ptr, role.data(), roleLen); ptr += roleLen;
        memcpy(ptr, &contentLen, 4); ptr += 4;
        memcpy(ptr, content.data(), contentLen);

        std::lock_guard<std::mutex> lock(sendQueueMutex_);
        sendQueue_.push_back({std::move(buf), CHAN_RELIABLE, ENET_PACKET_FLAG_RELIABLE});
    }

    void FeedClient::RequestChatSync(uint32_t lastSeq)
    {
        // Format: [msgType:1][lastSeq:4]
        std::vector<uint8_t> buf(5);
        buf[0] = static_cast<uint8_t>(NetMsgType::ChatSyncRequest);
        memcpy(buf.data() + 1, &lastSeq, 4);

        std::lock_guard<std::mutex> lock(sendQueueMutex_);
        sendQueue_.push_back({std::move(buf), CHAN_RELIABLE, ENET_PACKET_FLAG_RELIABLE});
    }

    void FeedClient::SendStreamPacket(const uint8_t* data, size_t len)
    {
        if (!data || len == 0) return;
        std::lock_guard<std::mutex> lock(sendQueueMutex_);
        // Drop old video frames — only the latest matters
        if (len >= 1 && static_cast<NetMsgType>(data[0]) == NetMsgType::ScreenFrame)
            DropOldVideoFromSendQueue();
        sendQueue_.push_back({std::vector<uint8_t>(data, data + len), CHAN_STREAM, ENET_PACKET_FLAG_UNSEQUENCED});
    }

    void FeedClient::SendStreamPacket(std::vector<uint8_t>&& data)
    {
        if (data.empty()) return;
        std::lock_guard<std::mutex> lock(sendQueueMutex_);
        // Drop old video frames — only the latest matters
        if (data.size() >= 1 && static_cast<NetMsgType>(data[0]) == NetMsgType::ScreenFrame)
            DropOldVideoFromSendQueue();
        sendQueue_.push_back({std::move(data), CHAN_STREAM, ENET_PACKET_FLAG_UNSEQUENCED});
    }

    void FeedClient::DropOldVideoFromSendQueue()
    {
        // Remove old video frames from queue to prevent buffer bloat.
        for (auto it = sendQueue_.begin(); it != sendQueue_.end(); )
        {
            if (it->channel == CHAN_STREAM && !it->data.empty()
                && static_cast<NetMsgType>(it->data[0]) == NetMsgType::ScreenFrame)
                it = sendQueue_.erase(it);
            else
                ++it;
        }
    }

    void FeedClient::FlushSendQueue()
    {
        std::vector<QueuedPacket> batch;
        {
            std::lock_guard<std::mutex> lock(sendQueueMutex_);
            if (sendQueue_.empty()) return;
            batch.swap(sendQueue_);
        }
        if (!server_) return;
        for (auto& queued : batch)
        {
            ENetPacket* pkt = enet_packet_create(
                queued.data.data(), queued.data.size(), queued.flags);
            enet_peer_send(server_, queued.channel, pkt);
        }
        // Flush immediately — don't wait for next enet_host_service cycle
        enet_host_flush(host_);
    }

    void FeedClient::CleanupConnection()
    {
        if (server_ && host_)
        {
            enet_peer_disconnect_now(server_, 0);
            server_ = nullptr;
        }
        if (host_)
        {
            enet_host_destroy(host_);
            host_ = nullptr;
        }
        latencyMs_ = -1.f;
        packetLoss_ = 0.f;
    }

    void FeedClient::AttemptReconnect()
    {
        CleanupConnection();
        reconnectAttempts_++;
        state_ = NetState::Disconnected;

        spdlog::info("[FeedClient] Reconnecting in {:.0f}s (attempt #{})",
                     kReconnectDelaySec, reconnectAttempts_.load());

        auto deadline = std::chrono::steady_clock::now()
                      + std::chrono::milliseconds(static_cast<int>(kReconnectDelaySec * 1000));
        while (running_.load() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    void FeedClient::NetworkLoop(std::string hostAddr, uint16_t port)
    {
        while (running_.load())
        {
            host_ = enet_host_create(nullptr, 1, NET_CHANNEL_COUNT, 0, 0);
            if (!host_)
            {
                spdlog::error("[FeedClient] Failed to create ENet client host");
                state_ = NetState::Disconnected;
                if (!running_.load()) break;
                AttemptReconnect();
                continue;
            }

            ENetAddress addr;
            if (enet_address_set_host(&addr, hostAddr.c_str()) != 0)
            {
                spdlog::error("[FeedClient] DNS resolve failed for '{}'", hostAddr);
                CleanupConnection();
                if (!running_.load()) break;
                AttemptReconnect();
                continue;
            }
            addr.port = port;

            server_ = enet_host_connect(host_, &addr, NET_CHANNEL_COUNT, 0);
            if (!server_)
            {
                spdlog::error("[FeedClient] No available peer slot");
                CleanupConnection();
                if (!running_.load()) break;
                AttemptReconnect();
                continue;
            }

            state_ = NetState::Connecting;
            connectStart_ = std::chrono::steady_clock::now();
            lastHeartbeatMs_ = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
            lastHeartbeatSent_ = std::chrono::steady_clock::now();

            bool shouldReconnect = false;

            while (running_.load())
            {
                if (!host_) { shouldReconnect = true; break; }

                auto now = std::chrono::steady_clock::now();

                if (state_.load() == NetState::Connecting)
                {
                    double elapsed = std::chrono::duration<double>(now - connectStart_).count();
                    if (elapsed > kConnectTimeoutSec)
                    {
                        spdlog::warn("[FeedClient] Connection timed out");
                        shouldReconnect = true;
                        break;
                    }
                }

                if (state_.load() == NetState::Connected)
                {
                    double sinceSent = std::chrono::duration<double>(now - lastHeartbeatSent_).count();
                    if (sinceSent >= 1.0)
                    {
                        NetHeartbeatPacket hb;
                        hb.serverTime = std::chrono::duration_cast<std::chrono::milliseconds>(
                            now.time_since_epoch()).count();

                        ENetPacket* pkt = enet_packet_create(&hb, sizeof(hb), ENET_PACKET_FLAG_RELIABLE);
                        enet_peer_send(server_, CHAN_RELIABLE, pkt);
                        lastHeartbeatSent_ = now;
                    }

                    float timeSinceHb = GetTimeSinceLastHeartbeat();
                    if (timeSinceHb > kHeartbeatTimeoutSec)
                    {
                        spdlog::warn("[FeedClient] Heartbeat timeout ({:.1f}s), reconnecting...",
                                     timeSinceHb);
                        shouldReconnect = true;
                        break;
                    }

                    // Drain queued stream packets (sent from other threads)
                    FlushSendQueue();
                }
                else
                {
                    // Also flush during Connecting — identity packets may be queued
                    FlushSendQueue();
                }

                // Service ENet with timeout=0 (non-blocking) so we can flush
                // queued outbound packets with minimal latency.
                ENetEvent event;
                bool hadActivity = false;
                while (enet_host_service(host_, &event, 0) > 0)
                {
                    hadActivity = true;
                    switch (event.type)
                    {
                    case ENET_EVENT_TYPE_CONNECT:
                        state_ = NetState::Connected;
                        lastHeartbeatMs_ = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count();
                        reconnectAttempts_ = 0;
                        identitySent_ = false;
                        SendIdentity();
                        // Request missed chat messages if we had any before disconnect
                        {
                            uint32_t lastSeq = lastSyncSeq_.load();
                            if (lastSeq > 0)
                            {
                                spdlog::info("[FeedClient] Requesting chat recovery from seq {}", lastSeq);
                                // Build request packet directly (we're on the net thread)
                                std::vector<uint8_t> reqBuf(5);
                                reqBuf[0] = static_cast<uint8_t>(NetMsgType::ChatSyncRequest);
                                memcpy(reqBuf.data() + 1, &lastSeq, 4);
                                ENetPacket* pkt = enet_packet_create(
                                    reqBuf.data(), reqBuf.size(), ENET_PACKET_FLAG_RELIABLE);
                                enet_peer_send(server_, CHAN_RELIABLE, pkt);
                            }
                        }
                        spdlog::info("[FeedClient] Connected to server");
                        break;

                    case ENET_EVENT_TYPE_DISCONNECT:
                        state_ = NetState::Disconnected;
                        server_ = nullptr;
                        latencyMs_ = -1.f;
                        packetLoss_ = 0.f;
                        spdlog::warn("[FeedClient] Disconnected from server");
                        shouldReconnect = true;
                        break;

                    case ENET_EVENT_TYPE_RECEIVE:
                        HandlePacket(event.packet);
                        enet_packet_destroy(event.packet);
                        break;

                    default:
                        break;
                    }
                }

                if (shouldReconnect) break;

                // Flush any packets that were queued during HandlePacket callbacks
                // (e.g., stream packets generated in response to received data).
                if (hadActivity && state_.load() == NetState::Connected)
                    FlushSendQueue();

                // If no network activity and no queued sends, yield briefly
                // to avoid busy-spinning.  When streaming, the send queue or
                // incoming packets keep us busy — sleep is only hit during idle.
                if (!hadActivity)
                {
                    bool hasQueued;
                    {
                        std::lock_guard<std::mutex> lock(sendQueueMutex_);
                        hasQueued = !sendQueue_.empty();
                    }
                    if (!hasQueued)
                        std::this_thread::sleep_for(std::chrono::microseconds(500));
                }
            }

            if (!running_.load()) break;

            if (shouldReconnect)
                AttemptReconnect();
        }

        CleanupConnection();
    }

    void FeedClient::HandlePacket(ENetPacket* packet)
    {
        if (packet->dataLength < 1) return;

        auto msgType = static_cast<NetMsgType>(packet->data[0]);

        switch (msgType)
        {
        case NetMsgType::Data:
        {
            if (packet->dataLength < sizeof(NetDataPacket)) break;

            NetDataPacket hdr;
            memcpy(&hdr, packet->data, sizeof(hdr));

            size_t expectedMin = sizeof(NetDataPacket) + hdr.topicLen + sizeof(NetDataPayload);
            if (packet->dataLength < expectedMin) break;

            std::string topic(reinterpret_cast<const char*>(packet->data + sizeof(NetDataPacket)),
                              hdr.topicLen);

            NetDataPayload payload;
            memcpy(&payload, packet->data + sizeof(NetDataPacket) + hdr.topicLen, sizeof(payload));

            FeedData fd;
            fd.topic     = topic;
            fd.value1    = payload.value1;
            fd.value2    = payload.value2;
            fd.value3    = payload.value3;
            fd.value4    = payload.value4;
            fd.value5    = payload.value5;
            fd.timestamp = payload.timestamp;

            {
                std::lock_guard<std::mutex> lock(dataMutex_);
                latestData_[topic] = fd;
            }

            {
                std::lock_guard<std::mutex> lock(callbackMutex_);
                if (callback_)
                    callback_(fd);
            }
            break;
        }
        case NetMsgType::Heartbeat:
        {
            if (packet->dataLength >= sizeof(NetHeartbeatPacket))
            {
                NetHeartbeatPacket hb;
                memcpy(&hb, packet->data, sizeof(hb));

                auto now = std::chrono::steady_clock::now();
                int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    now.time_since_epoch()).count();
                float rtt = static_cast<float>(nowMs - hb.serverTime);
                latencyMs_ = rtt;
                lastHeartbeatMs_ = nowMs;

                // Update packet loss from ENet peer stats
                if (server_)
                    packetLoss_ = static_cast<float>(server_->packetLoss) / static_cast<float>(ENET_PEER_PACKET_LOSS_SCALE);
            }
            break;
        }
        case NetMsgType::ChatRequest:
        {
            // Host client receives a chat request from the server
            // Format: [msgType:1][requestId:4][msgLen:4][msg:N][sysLen:4][sys:N]
            if (packet->dataLength < 13) break;

            uint32_t requestId;
            memcpy(&requestId, packet->data + 1, 4);
            uint32_t msgLen;
            memcpy(&msgLen, packet->data + 5, 4);

            if (packet->dataLength < 9u + msgLen + 4u) break;  // need msg + sysLen field
            std::string message(reinterpret_cast<const char*>(packet->data + 9), msgLen);

            uint32_t sysLen;
            memcpy(&sysLen, packet->data + 9 + msgLen, 4);
            std::string systemPrompt;
            if (packet->dataLength >= 13u + msgLen + sysLen)
                systemPrompt.assign(reinterpret_cast<const char*>(packet->data + 13 + msgLen), sysLen);

            {
                std::lock_guard<std::mutex> lock(callbackMutex_);
                if (chatRequestCallback_)
                    chatRequestCallback_(requestId, message, systemPrompt);
            }
            break;
        }
        case NetMsgType::ChatSync:
        {
            // Format: [msgType:1][seq:4][timestamp:8][roleLen:1][role:N][contentLen:4][content:N]
            if (packet->dataLength < 18) break;

            uint32_t seq;
            memcpy(&seq, packet->data + 1, 4);

            int64_t timestamp;
            memcpy(&timestamp, packet->data + 5, 8);
            uint8_t roleLen = packet->data[13];
            if (packet->dataLength < 18u + roleLen) break;

            std::string role(reinterpret_cast<const char*>(packet->data + 14), roleLen);

            uint32_t contentLen;
            memcpy(&contentLen, packet->data + 14 + roleLen, 4);
            std::string content;
            if (packet->dataLength >= 18u + roleLen + contentLen)
                content.assign(reinterpret_cast<const char*>(packet->data + 18 + roleLen), contentLen);

            // Track last received sequence for gap detection
            lastSyncSeq_ = seq;

            {
                std::lock_guard<std::mutex> lock(callbackMutex_);
                if (chatSyncCallback_)
                    chatSyncCallback_(seq, role, content, timestamp);
            }
            break;
        }
        case NetMsgType::ScreenFrame:
        case NetMsgType::AudioChunk:
        {
            // Forward raw packet to stream callback (CaptureStream will parse)
            std::lock_guard<std::mutex> lock(callbackMutex_);
            if (streamPacketCallback_)
                streamPacketCallback_(packet->data, packet->dataLength);
            break;
        }
        default:
            break;
        }
    }

    FeedData FeedClient::GetLatest(const std::string& topic) const
    {
        std::lock_guard<std::mutex> lock(dataMutex_);
        auto it = latestData_.find(topic);
        if (it != latestData_.end())
            return it->second;
        return {};
    }

    float FeedClient::GetLatestValue(const std::string& topic) const
    {
        std::lock_guard<std::mutex> lock(dataMutex_);
        auto it = latestData_.find(topic);
        if (it != latestData_.end())
            return it->second.value1;
        return 0.f;
    }

    float FeedClient::GetTimeSinceLastHeartbeat() const
    {
        auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        return static_cast<float>(nowMs - lastHeartbeatMs_.load()) / 1000.f;
    }

} // namespace eighty
