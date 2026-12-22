#pragma once
#include "core/common.hpp"
#include "types/ids.hpp"
#include "types/vector.hpp"
#include <map>
#include "profiling/locks.hpp"
#include <clientlib_publicdefinitions.h>
#include <public_rare_definitions.h>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <shared_mutex>
#include <atomic>
#include <chrono>
#include <vector>

//All Teamspeak interaction should be in here as static methods.

class TeamspeakServerData {
public:
    TeamspeakServerData() = default;
    ~TeamspeakServerData() = default;
    std::vector<dataType::TSClientID> getMutedClients();
    void setClientMuteStatus(dataType::TSClientID, bool muted);
    bool getClientMuteStatus(dataType::TSClientID);
    void clearMutedClients();
    dataType::TSClientID getMyClientID();
    void setMyClientID(dataType::TSClientID val);
    std::string getMyOriginalNickname();
    void setMyOriginalNickname(std::string val);
    dataType::TSChannelID getMyOriginalChannel();
    void setMyOriginalChannel(dataType::TSChannelID val);
    TSChannelID myLastKnownChannel{ -1 };//Only called via Teamspeak Events. So not multi-threaded
    //We left the serious channel during the game (ourselves or moved by someone): don't move us back periodically
    //or at game end, and leave voices unprocessed. Read by the audio thread.
    //Cleared when we are back in it, on game start and when the channel name or password changes.
    std::atomic<bool> leftSeriousChannel{ false };
    //moveFromSeriousChannel requested a move out: that move isn't the player leaving (the game may be back already
    //when it arrives, after a pipe timeout)
    std::atomic<bool> movingOutOfSeriousChannel{ false };

    //Returns false if a rename to this nickname was already requested less than renameRetryInterval ago, else records the request
    bool shouldRequestRename(const std::string& nickname);
    void clearRenameRequest();

    TSChannelID getChannelIDFromName(const std::string& channelName);
    //Adds or renames one channel
    void setChannelName(TSChannelID channelID, std::string channelName);
    void removeChannel(TSChannelID channelID);
    //Replaces the whole cache. For equal names the later channel wins.
    void setChannelCache(std::vector<std::pair<TSChannelID, std::string>> channels);

private:
    //Must hold m_criticalSection. Drops channelName -> channelID, falls back to another channel with that name
    void dropChannelName(const std::string& channelName, TSChannelID channelID);

    CriticalSectionLock m_criticalSection{"TeamspeakServerData"};
    std::unordered_set<dataType::TSClientID> mutedClients;
    std::string myOriginalNickname;
    TSClientID myClientID{ -1 };//Too small to need mutex
    TSChannelID myOriginalChannel{ -1 };
    std::unordered_map<std::string, TSChannelID> channelNameToID;
    std::map<TSChannelID, std::string> channelIDToName;
    std::string lastRenameRequest;
    std::chrono::steady_clock::time_point lastRenameRequestTime;
};




class Teamspeak {
public:
    Teamspeak();
    ~Teamspeak() = default;
    static TSServerID getCurrentServerConnection();
    static void unmuteAll(TSServerID serverConnectionHandlerID = Teamspeak::getCurrentServerConnection());
    static void setClientMute(TSServerID serverConnectionHandlerID, TSClientID clientID, bool mute);
    static void setClientMute(TSServerID serverConnectionHandlerID, std::vector<TSClientID> clientIds, bool mute);
    //Mutes again the clients we muted that the user unmuted by hand in TS
    static void reapplyMutes(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    static void moveToSeriousChannel(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    static void moveFromSeriousChannel(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    //Whether we left the serious channel during the game, see TeamspeakServerData::leftSeriousChannel
    static bool hasLeftSeriousChannel(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    static void clearLeftSeriousChannel(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    static bool setMyNicknameToGameName(TSServerID serverConnectionHandlerID, const std::string& nickname);
    static void resetMyNickname(TSServerID serverConnectionHandlerID = getCurrentServerConnection());


    static bool isConnected(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    static TSClientID getMyId(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    static bool isInChannel(TSServerID serverConnectionHandlerID, TSClientID clientId, const std::string& channelToCheck);
    static std::string getChannelName(TSServerID serverConnectionHandlerID = getCurrentServerConnection(), TSClientID clientId = getMyId());
    static TSChannelID getChannelOfClient(TSServerID serverConnectionHandlerID = getCurrentServerConnection(), TSClientID clientId = getMyId());
    static std::string getServerName(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    static std::string getServerUID(TSServerID serverConnectionHandlerID = getCurrentServerConnection());
    static bool isTalking(TSServerID currentServerConnectionHandlerID, TSClientID clientID);
    static std::vector<TSClientID> getChannelClients(TSServerID serverConnectionHandlerID, TSChannelID channelId);
    static std::string getMyNickname(TSServerID serverConnectionHandlerID);

    static TSChannelID findChannelByName(TSServerID serverConnectionHandlerID, const std::string& channelName);
    //Channel set by serious_channelName (name or "ID:<id>"), 0 if not set or not found
    static TSChannelID getSeriousChannelID(TSServerID serverConnectionHandlerID);

    static std::string getMetaData(TSServerID serverConnectionHandlerID, TSClientID clientId);
    static void setMyMetaData(const std::string & metaData);
    static std::string getClientNickname(TSServerID serverConnectionHandlerID, TSClientID clientId);
    static void setMyClient3DPosition(TSServerID serverConnectionHandlerID, Position3D pos);
    static void setClient3DPosition(TSServerID serverConnectionHandlerID, TSClientID clientId, Position3D pos);

    static void sendPluginCommand(TSServerID serverConnectionHandlerID, std::string_view pluginID, std::string_view command, PluginTargetMode targetMode, std::vector<TSClientID> targets = {});
    static void playWavFile(const std::string& filePath);

    static void setVoiceDisabled(TSServerID serverConnectionHandlerID, bool disabled);


    // taken from https://github.com/MadStyleCow/A2TS_Rebuild/blob/master/src/ts3plugin.cpp#L1367
    static bool hlp_checkVad();
    static void hlp_enableVad();
    static void hlp_disableVad();

    static void log(std::string, unsigned long errorCode, LogLevel level = LogLevel_INFO);
    static void printMessageToCurrentTab(const char* msg);

    //Internal use
    static void _onConnectStatusChangeEvent(TSServerID serverConnectionHandlerID, ConnectStatus newState);
    static void _onChannelSwitchedEvent(TSServerID serverConnectionHandlerID, TSChannelID newChannel);
    static void _onClientMoved(TSServerID serverConnectionHandlerID, TSClientID clientID, TSChannelID oldChannel, TSChannelID newChannel);
    static void _onClientJoined(TSServerID serverConnectionHandlerID, TSClientID clientID, TSChannelID channel);
    static void _onClientLeft(TSServerID serverConnectionHandlerID, TSClientID clientID);
    static void _onClientUpdated(TSServerID serverConnectionHandlerID, TSClientID clientID);
    static void _onInit();
    static void _updateChanneNameCache(TSServerID serverConnectionHandlerID);
    static void _updateChannelName(TSServerID serverConnectionHandlerID, TSChannelID channelID);
    static void _removeChannelName(TSServerID serverConnectionHandlerID, TSChannelID channelID);
private:
    static Teamspeak& getInstance();  //Used for accessing stored variables

    //serverData is used from the TS callback, pipe, command and audio threads and erased on disconnect.
    //Entries are shared_ptrs so a caller keeps its entry alive even if it gets erased meanwhile.
    //Creates the entry if missing. Use only for writes, never from the audio thread.
    static std::shared_ptr<TeamspeakServerData> getServerData(TSServerID serverConnectionHandlerID);
    //Returns nullptr if there is no entry. Never inserts.
    static std::shared_ptr<TeamspeakServerData> findServerData(TSServerID serverConnectionHandlerID);

    std::shared_mutex serverDataLock;
    std::map<dataType::TSServerID, std::shared_ptr<TeamspeakServerData>> serverData;

};

