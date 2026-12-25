#pragma once

#include "HmacSha256.h"
#include "nswfl_crc32.h"
#include "PeerMessageChecks.h"
#include "tamem.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <queue>
#include <random>
#include <thread>
#include <vector>

#include "windows.h"

#undef min
#undef max

class SingleHook;
struct FeatureStruct;

enum class ChallengeResponseCommand : char {
	ChallengeRequest = 1,				// Request remote players to calculate and reply verification hashes
	LegacyCrc32Reply = 2,
	TDrawVersionRequest = 3,			// Request remote players to reply advertise their TDraw crc in chat
	Gp3VersionRequest = 4,				// Request remote players to reply advertise their gp3 crc in chat
	TPlayVersionRequest = 5,			// Request remote players to reply advertise their D/TPlayX crc in chat
	ExeVersionRequest = 6,				// Request remote players to reply advertise their TotalA.exe crc in chat
	AllVersionRequest = 7,				// Request remote players to reply advertise all crcs in chat
	ChallengeHashReplyModules = 32,		// Challenge Reply with hash of exe/dll modules
	ChallengeHashReplyGameData = 33,	// Challenge Reply with hash of game data
};

#pragma pack(1)
struct ChallengeResponseMessage {
	char chatByte;	// 0x05
	char nullText;  // 0x00
	char msgId;		// ChatHijackId::ChallengeResponse (0x2b)
	short size;		// sizeof(ChallengeReponseMessage)
	ChallengeResponseCommand command;
	char data[32];  // for requests, data is the nonce; for replys data is the hash
	char pad[27];
};	// 65 bytes

#pragma pack()

static_assert(sizeof(ChallengeResponseMessage) == 65,
              "ChallengeResponseMessage must be exactly 65 bytes (matches CHAT_05 size)");
// Byte 64 (the last byte of the 65-byte chat envelope) must remain zero so
// gpgnet4ta's TPacket sizer (tapacket/TPacket.cpp:286) does not trigger its
// "older recorder emitted long chat" fallback and over-read into the next
// subpacket. The pad spans through byte 64 and is zero-init via memset.
static_assert(offsetof(ChallengeResponseMessage, pad) + sizeof(ChallengeResponseMessage::pad) == 65,
              "pad must occupy through byte 64; byte 64 must remain zero-init");

class ChallengeResponse
{
public:
	ChallengeResponse();
	~ChallengeResponse();

	static ChallengeResponse* GetInstance();

	// Queue a job onto the below-normal-priority worker thread. Public so
	// other deferred-IO call sites in this module can share the worker.
	void EnqueueJob(std::function<void()> job);

	static void OnBattleroomCommandExeReport(const std::vector<std::string>&);
	static void OnBattleroomCommandTdReport(const std::vector<std::string>&);
	static void OnBattleroomCommandTpReport(const std::vector<std::string>&);
	static void OnBattleroomCommandGp3Report(const std::vector<std::string>&);
	static void OnBattleroomCommandCrcReport(const std::vector<std::string>&);

	bool HasFeatureMapSnapshot() { return m_featureMapSnapshot.get() != NULL; }
	void SnapshotModules();
	void SnapshotFeatureMap();
	void NewNonse(char *nonse, int len);
	void ComputeChallengeResponse(const char *nonse, char *modulesHash, char *gameDataHash, bool *done=NULL, std::string *completionMessage=NULL,
		std::shared_ptr<std::vector<UnitDefStruct>> unitDefSnapshot = nullptr);
	void RequestReply(unsigned dpid, const char *nonce);	// a peer's ChallengeRequest: answered from the next tick
	void StartRequestedReplies(int gameTime);
	bool AllowVersionReport(ChallengeResponseCommand command);	// false: everyone has just been sent this report
	void InitPlayerResponse(unsigned dpid, char *nonse, int len);
	void SetPlayerModulesResponse(unsigned dpid, const char *hash, int len);
	void SetPlayerGameDataResponse(unsigned dpid, const char *hash, int len);
	int VerifyResponses(bool logEnable);
	void LogAll(const std::string& filename);
	// Dev-only recovery dump (units-cost corpus). Writes a fresh CSV of the live
	// UnitDef table: UnitInfoID -> name, buildcostmetal, buildcostenergy, ... .
	// Safe to call standalone — reads live taPtr->UnitDef, no snapshot needed
	// (unlike LogFeatures). Used by the TDRAW_DUMP_UNITS_ON_LOAD hook in Unlock().
	void DumpUnitDefsForRecovery(const std::string& filename);

	// Reproduces the demo compiler's "unitsHash" — the value stored under that key
	// in faf.game_stats.replay_meta, so a dump named with it joins straight onto a
	// game row. Returns "" when it cannot be computed (see the .cpp for when).
	std::string ComputeUnitDataHash();

	static std::string GetReportString(const std::pair<unsigned, std::string> &crcAndFilename, const std::string* optionalVersion);
	std::string GetAllReportString();

	std::string GetTDrawVersionString();
	std::pair<unsigned, std::string> GetTotalACrc();
	std::pair<unsigned, std::string> GetTDrawCrc();
	std::pair<unsigned, std::string> GetTPlayXCrc();
	std::pair<unsigned, std::string> GetGp3Crc();
	void logResponses();

#pragma pack(1)
	struct ComputeChallengeResponseResult
	{
		ComputeChallengeResponseResult(unsigned _fromDpid, unsigned _toDpid, const char *_nonse, unsigned _nonseLen) :
			ready(false),
			sent(false),
			fromDpid(_fromDpid),
			toDpid(_toDpid)
		{
			std::memset(nonse, 0, sizeof(nonse));
			std::memcpy(nonse, _nonse, std::min(sizeof(nonse), _nonseLen));
		}

		bool ready;
		bool sent;
		std::string completionMessage;
		unsigned fromDpid;
		unsigned toDpid;
		char nonse[SHA256_DIGEST_LENGTH];
		ChallengeResponseMessage results[2];
	};
#pragma pack()
	std::vector < std::shared_ptr<ComputeChallengeResponseResult> > m_challengeResponseReplyQueue;

private:

	struct ResponseContext
	{
		bool modulesResponseReceived;
		bool gameDataResponseReceived;
		bool ourHashesComputed;
		std::string completionMessage;
		char nonse[SHA256_DIGEST_LENGTH];
		char modulesResponse[SHA256_DIGEST_LENGTH];
		char gameDataResponse[SHA256_DIGEST_LENGTH];
		char ourModulesHash[SHA256_DIGEST_LENGTH];
		char ourGameDataHash[SHA256_DIGEST_LENGTH];
	};

	static std::unique_ptr<ChallengeResponse> m_instance;

	static const unsigned FEATURE_MASK = 0x0ff0;
	static const unsigned LOS_TYPE_MASK = 7u;
	static const unsigned SOFTWARE_DEBUG_MODE_MASK =
		softwaredebugmode::CheatsEnabled |
		softwaredebugmode::InvulnerableFeatures |
		softwaredebugmode::Doubleshot |
		softwaredebugmode::Halfshot |
		softwaredebugmode::Radar;

	std::shared_ptr<FeatureStruct[]> m_featureMapSnapshot;
	std::vector< std::shared_ptr<std::vector<unsigned char> > > m_moduleInitialDiskSnapshots;
	std::vector< std::string > m_moduleInitialDiskSnapshotFilenames;
	std::vector< std::unique_ptr<SingleHook> > m_hooks;
	std::map<unsigned, ResponseContext> m_responses;	// keyed by dpid

	PeerMessage::ChallengeBook m_requests;
	PeerMessage::RepeatWindow m_versionReports[int(ChallengeResponseCommand::AllVersionRequest) + 1];

	taflib::CRC32 m_crc;
	std::mt19937 m_rng;

	std::vector<bool> getUsedWeaponIds();

	std::vector<std::string> GetModulePaths();
	void SnapshotModule(HMODULE hModule);
	void SnapshotFile(const char* filename);

	void HashModules(HmacSha256Calculator &hmac, std::ostream &log);
	void HashWeapons(HmacSha256Calculator& hmac);
	void HashFeatures(HmacSha256Calculator& hmac);
	void HashUnits(HmacSha256Calculator& hmac, const std::vector<UnitDefStruct>* unitDefSnapshot);
	void HashGamingState(HmacSha256Calculator& hmac);
	void HashMapSnapshot(HmacSha256Calculator& hmac);

	void LogWeapons(const std::string& filename);
	void LogFeatures(const std::string& filename);
	// stableAcrossGames=false (the ErrorLog path) mirrors what HashUnits fed the
	// anticheat HMAC, so a side-by-side diff of two players' logs explains a hash
	// mismatch. true (the recovery-dump path) instead drops every field that
	// varies with the map or the lobby settings, so two dumps of one mod version
	// compare equal. The two are mutually exclusive — see the .cpp.
	void LogUnits(const std::string& filename, bool stableAcrossGames = false);
	void LogGamingState(const std::string& filename);
	void LogMapSnapshot(const std::string& filename);
	void LogGameFileLookup(const std::string& filename);

	static void handleBattleroomReportCommand(const std::string& str, ChallengeResponseCommand cmd);

	// Single dedicated worker, pre-created at construction (avoids
	// first-thread-create cost on incoming-packet hot path). Size=1 by
	// design: ComputeChallengeResponse is memory-bandwidth bound and we
	// have a 9-second budget, so serial below-normal runs faster overall
	// than parallel workers contending the L3 with the main thread.
	void StartWorker();
	void StopWorker();
	void WorkerLoop();

	std::thread             m_worker;
	std::mutex              m_jobMutex;
	std::condition_variable m_jobCv;
	std::queue<std::function<void()>> m_jobQueue;
	std::atomic<bool>       m_workerStop{false};
};
