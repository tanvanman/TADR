#include "ChallengeResponse.h"
#include "AlliedProjectileCollision.h"
#include "config.h"
#include "BattleroomCommands.h"
#include "ChatHijackIds.h"
#include "PacketChatRouter.h"
#include "HudNotifications.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "Md5.h"
#include "random_code_seg_keys.h"
#include "tafunctions.h"
#include "unitrotate.h"
#include "Profiler.h"

#include <iomanip>
#include <functional>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

#include <psapi.h>
#include <wincrypt.h>

#pragma comment(lib, "Version.lib")

#define CONCAT_HELPER(x, y) x ## y
#define CONCAT(x, y) CONCAT_HELPER(x, y)
#define STRINGIFY_HELPER(x) #x
#define STRINGIFY(x) STRINGIFY_HELPER(x)
#define RANDOM_CODE_SEG_NEXT CONCAT(RANDOM_CODE_SEG_, __COUNTER__)
//#define RANDOM_CODE_SEG_NEXT 0

#define MULTITHREADED

std::unique_ptr<ChallengeResponse> ChallengeResponse::m_instance = NULL;

extern HINSTANCE HInstance;

static void InitChallengeResponseMessage(ChallengeResponseMessage &msg, ChallengeResponseCommand cmd)
{
	std::memset(&msg, 0, sizeof(msg));
	msg.chatByte = 0x05;
	msg.nullText = 0x00;
	msg.msgId = ChatHijackId::ChallengeResponse;
	msg.size = sizeof(ChallengeResponseMessage);
	msg.command = cmd;
}

static bool IsChallengeResponseMessage(const ChallengeResponseMessage& msg)
{
	return msg.chatByte == 0x05 && msg.nullText == 0x00 && msg.msgId == ChatHijackId::ChallengeResponse && msg.size == sizeof(ChallengeResponseMessage);
}

static std::string toLowerCase(const std::string& str) {
	std::string result;
	for (char c : str) {
		result += std::tolower(c);
	}
	return result;
}

static bool endsWith(const std::string& fullString, const std::string& ending) {
	if (fullString.length() >= ending.length()) {
		return (0 == fullString.compare(fullString.length() - ending.length(), ending.length(), ending));
	}
	else {
		return false;
	}
}

static std::tuple<std::string, std::string, std::string> getFilenameComponents(const std::string& path) {
	std::string directory;
	std::string filename;
	std::string extension;

	std::size_t pos = path.find_last_of('\\');
	if (pos != std::string::npos) {
		directory = path.substr(0, pos);
		filename = path.substr(pos + 1);
	}
	else {
		filename = path;
	}

	pos = filename.find_last_of('.');
	if (pos != std::string::npos) {
		std::string temp = filename;
		filename = temp.substr(0, pos);
		extension = temp.substr(pos + 1);
	}

	return std::make_tuple(directory, filename, extension);
}

static void encodeInteger(unsigned x, char* s, int nDigits)
{
	// all unique TA-printable characters
	const char digits[] =
		"!\"#$%&'*+,-./0123456789:;<=>?"
		"@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_"
		"`abcdefghijklmnopqrstuvwxyz{|}~"
		"\x80\x81\x82\x83\x84\x85\x86\x87\x88\x89\x8A\x8B\x8C\x8D\x8E\x8F"
		"\x90\x91\x92\x93\x94\x95\x96\x97\x98\x99\x9A\x9B\x9C\x9D\x9E\x9F"
		"\xA0\xA1\xA2\xA3\xA4\xA5\xA6\xA7\xA8\xA9\xAA\xAB\xAC\xAD\xAE\xAF"
		"\xB0\xB1"
		"\xCD"
		"\xD3\xDA\xDF";

	const int base = std::strlen(digits);

	if (nDigits < 1) {
		nDigits = 1;
	}

	int i = 0;
	s[nDigits] = '\0';

	for (i = nDigits-1; i >= 0; i--) {
		s[i] = digits[x % base];
		x /= base;
	}
}

static void broadcastChatMessage(const std::string& text)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	char buffer[65] = { 0 };
	buffer[0] = 0x05; // chat
	std::memcpy(buffer + 1, text.c_str(), std::min(text.size(), sizeof(buffer)-2));
	unsigned fromDpid = taPtr->Players[taPtr->LocalHumanPlayer_PlayerID].DirectPlayID;
	HAPI_BroadcastMessage(fromDpid, buffer, sizeof(buffer));
}

// keep a record of which units, weapon and features come from which file/hpi/ccx/ufo/gp3
static std::map<std::string, std::string> gamePathToHpiLookup;
static std::string UnitsStr = toLowerCase((const char*)0x503920);
static std::string WeaponsStr = toLowerCase((const char*)0x50392c);
static std::string FeaturesStr = toLowerCase((const char*)0x502c7c);
static std::string ScriptsStr = toLowerCase((const char*)0x503740);

// requested game path is file on the native file system
unsigned int LogGamePathAddr1 = 0x4bb332;
#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
int __stdcall LogGamePathProc1(PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.LogGamePath1");
	if (X86StrackBuffer->Eax) {
		std::string gameFile = toLowerCase((const char*)X86StrackBuffer->Edi);
		if (gameFile.find(UnitsStr) == 0 || gameFile.find(WeaponsStr) == 0 || gameFile.find(FeaturesStr) == 0 || gameFile.find(ScriptsStr) == 0) {
			gamePathToHpiLookup[gameFile] = gameFile;
		}
	}
	return 0;
}
#pragma code_seg(pop)

// request game path is in an hpi/ccx/ufo/gp3 archive
unsigned int LogGamePathAddr2 = 0x4bb3a7;
#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
int __stdcall LogGamePathProc2(PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.LogGamePath2");
	std::string gameFile = toLowerCase(*(const char**)(X86StrackBuffer->Esp + 0x14));
	std::string hpiFile = (const char*)(X86StrackBuffer->Eax + 0x14);
	if (gameFile.find(UnitsStr) == 0 || gameFile.find(WeaponsStr) == 0 || gameFile.find(FeaturesStr) == 0 || gameFile.find(ScriptsStr) == 0) {
		gamePathToHpiLookup[gameFile] = hpiFile;
	}
	return 0;
}
#pragma code_seg(pop)

static const int REPLY_UNTIL = 15 * 30;		// no reply is sent from this game time on

unsigned int ChallengeResponseUpdateAddr = 0x4954b7;
#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
int __stdcall ChallengeResponseUpdateProc(PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.ChallengeResponseUpdate");
	// send out challenge-response requests at the right time
	// and then later make a big song and dance about anyone who failed or who hasn't replied
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	PlayerStruct* me = &taPtr->Players[taPtr->LocalHumanPlayer_PlayerID];
	if (!me->PlayerActive || me->DirectPlayID == 0 || (me->PlayerInfo->PropertyMask & WATCH) || DataShare->PlayingDemo) {
		return 0;
	}

	auto *cr = ChallengeResponse::GetInstance();
	cr->StartRequestedReplies(taPtr->GameTime);

	if (!cr->HasFeatureMapSnapshot()) {
		PROFILE_SCOPE("CR.SnapshotFeatureMap");
		cr->SnapshotFeatureMap();
		HudNotifications::GetInstance()->ClearLines("challenge");
	}

	else if (taPtr->GameTime == 6 * 30) { // at 6 sec
		PROFILE_SCOPE("CR.SendChallengeRequests");
		// send out challenge requests
		for (int n = 0; n < 10; ++n) {
			PlayerStruct* p = &taPtr->Players[n];
			if (p->PlayerActive && p->DirectPlayID != 0 && GetInferredPlayerType(p) == Player_RemoteHuman && !(p->PlayerInfo->PropertyMask & WATCH)) {
				ChallengeResponseMessage msg;
				InitChallengeResponseMessage(msg, ChallengeResponseCommand::ChallengeRequest);
				cr->NewNonse(msg.data, sizeof(msg.data));
				cr->InitPlayerResponse(p->DirectPlayID, msg.data, sizeof(msg.data));
				IDDrawSurface::OutptFmtTxt("[ChallengeResponseUpdateProc] sending msg=%d fromDpid=%u(%x) toDpid=%u(%x)",
					int(msg.command),
					me->DirectPlayID, me->DirectPlayID,
					p->DirectPlayID, p->DirectPlayID);
				HAPI_SendBuf(me->DirectPlayID, p->DirectPlayID, (const char*) & msg, sizeof(msg));
			}
		}
	}

	else if (taPtr->GameTime < REPLY_UNTIL)		// until 15 sec
	{
		PROFILE_SCOPE("CR.SendReplies");
		// attend to m_challengeResponseReplyQueue
		for (auto reply : ChallengeResponse::GetInstance()->m_challengeResponseReplyQueue)
		{
			if (reply->ready && !reply->sent)
			{
				reply->sent = true;
				IDDrawSurface::OutptTxt("[ChallengeResponseUpdateProc] ComputeChallengeResponse completed with output:");
				IDDrawSurface::OutptTxt(reply->completionMessage.c_str());
				if (reply->completionMessage.find_first_of("OK") == 0u)
				{
					IDDrawSurface::OutptFmtTxt("[ChallengeResponseUpdateProc] replying msg=%d and %d fromDpid=%u(%x) toDpid=%u(%x)",
						int(reply->results[0].command), int(reply->results[1].command),
						reply->fromDpid, reply->fromDpid,
						reply->toDpid, reply->toDpid);
					HAPI_SendBuf(reply->fromDpid, reply->toDpid, (char*)&reply->results[0], sizeof(reply->results));
				}
			}
		}
	}

	else if (taPtr->GameTime >= 15 * 30 &&	// after 15 sec
		taPtr->GameTime < 120 * 30 &&		// until 2 mins
		taPtr->GameTime % 30 == 0)			// every 1 sec
	{
		PROFILE_SCOPE("CR.VerifyResponses");
		// verify responses
		int failCount = ChallengeResponse::GetInstance()->VerifyResponses(taPtr->GameTime == 20 * 30);
		if (failCount > 0 && taPtr->GameTime == 20 * 30)		// at 20 secs
		{
			std::string text = std::string(me->Name) + " reports VerCheck issues with " + std::to_string(failCount) + " other players";
			SendText(text.c_str(), 0);
			broadcastChatMessage(text);
		}
	}

	else if (taPtr->GameTime == 120 * 30)	// at 2 mins: verification period over
	{
		HudNotifications::GetInstance()->ClearLines("challenge");
	}

	return 0;
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
static void HandleChallengeResponsePacket(unsigned replyDpid, const void* buf)
{
	PROFILE_SCOPE("CR.HandleIncomingPacket");
	// Guards (player active, not spectator, not demo) are enforced by PacketChatRouter.
	const ChallengeResponseMessage* msg = (const ChallengeResponseMessage*)buf;
	if (!IsChallengeResponseMessage(*msg))
		return;

	if (!ChallengeResponse::GetInstance()->AllowVersionReport(msg->command))
		return;
	if (msg->command != ChallengeResponseCommand::ChallengeRequest)		// logged when answered
		IDDrawSurface::OutptFmtTxt("[ChallengeResponse] received msg=%d from dpid=%u(%x) ...", int(msg->command), replyDpid, replyDpid);

	switch (msg->command) {
	case ChallengeResponseCommand::ChallengeRequest: {
		ChallengeResponse::GetInstance()->RequestReply(replyDpid, msg->data);
		break;
	}

	case ChallengeResponseCommand::LegacyCrc32Reply: {
		ChallengeResponse::GetInstance()->SetPlayerModulesResponse(replyDpid, msg->data, 4);
		ChallengeResponse::GetInstance()->SetPlayerGameDataResponse(replyDpid, msg->data+4, 4);
		break;
	}

	case ChallengeResponseCommand::ChallengeHashReplyModules: {
		IDDrawSurface::OutptTxt("[ReceiveChallengeOrResponseProc] received ChallengeHashReplyModules");
		ChallengeResponse::GetInstance()->SetPlayerModulesResponse(replyDpid, msg->data, SHA256_DIGEST_LENGTH);
		break;
	}

	case ChallengeResponseCommand::ChallengeHashReplyGameData: {
		IDDrawSurface::OutptTxt("[ReceiveChallengeOrResponseProc] received ChallengeHashReplyGameData");
		ChallengeResponse::GetInstance()->SetPlayerGameDataResponse(replyDpid, msg->data, SHA256_DIGEST_LENGTH);
		break;
	}

	case ChallengeResponseCommand::TDrawVersionRequest: {
		std::string versionString = ChallengeResponse::GetInstance()->GetTDrawVersionString();
		auto crcAndFilename = ChallengeResponse::GetInstance()->GetTDrawCrc();
		std::string str = ChallengeResponse::GetReportString(crcAndFilename, &versionString);
		ChatText(str.c_str());
		broadcastChatMessage(str);
		break;
	}

	case ChallengeResponseCommand::Gp3VersionRequest: {
		auto crcAndFilename = ChallengeResponse::GetInstance()->GetGp3Crc();
		std::string str = ChallengeResponse::GetReportString(crcAndFilename, NULL);
		ChatText(str.c_str());
		broadcastChatMessage(str);
		break;
	}

	case ChallengeResponseCommand::TPlayVersionRequest: {
		auto crcAndFilename = ChallengeResponse::GetInstance()->GetTPlayXCrc();
		std::string str = ChallengeResponse::GetReportString(crcAndFilename, NULL);
		ChatText(str.c_str());
		broadcastChatMessage(str);
		break;
	}

	case ChallengeResponseCommand::ExeVersionRequest: {
		auto crcAndFilename = ChallengeResponse::GetInstance()->GetTotalACrc();
		std::string str = ChallengeResponse::GetReportString(crcAndFilename, NULL);
		ChatText(str.c_str());
		broadcastChatMessage(str);
		break;
	}

	case ChallengeResponseCommand::AllVersionRequest: {
		std::string str = ChallengeResponse::GetInstance()->GetAllReportString();
		ChatText(str.c_str());
		broadcastChatMessage(str);
		break;
	}

	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
ChallengeResponse::ChallengeResponse():
	m_rng(std::random_device()())
{
#ifndef NDEBUG
	std::ofstream fs("ErrorLog.txt");	// clear the errorlog
#endif

	m_crc.Initialize();
	m_hooks.push_back(std::make_unique<InlineSingleHook>(ChallengeResponseUpdateAddr, 5, INLINE_5BYTESLAGGERJMP, ChallengeResponseUpdateProc));
	m_hooks.push_back(std::make_unique<InlineSingleHook>(LogGamePathAddr1, 5, INLINE_5BYTESLAGGERJMP, LogGamePathProc1));
	m_hooks.push_back(std::make_unique<InlineSingleHook>(LogGamePathAddr2, 5, INLINE_5BYTESLAGGERJMP, LogGamePathProc2));

	PacketChatRouter::GetInstance()->RegisterHandler(ChatHijackId::ChallengeResponse, HandleChallengeResponsePacket);

	SnapshotModules();

	BattleroomCommands::GetInstance()->RegisterCommand(".exereport", &ChallengeResponse::OnBattleroomCommandExeReport);
	BattleroomCommands::GetInstance()->RegisterCommand(".tdreport", &ChallengeResponse::OnBattleroomCommandTdReport);
	BattleroomCommands::GetInstance()->RegisterCommand(".tpreport", &ChallengeResponse::OnBattleroomCommandTpReport);
	BattleroomCommands::GetInstance()->RegisterCommand(".gp3report", &ChallengeResponse::OnBattleroomCommandGp3Report);
	BattleroomCommands::GetInstance()->RegisterCommand(".crcreport", &ChallengeResponse::OnBattleroomCommandCrcReport);

	StartWorker();
}
#pragma code_seg(pop)

ChallengeResponse::~ChallengeResponse()
{
	StopWorker();
}

void ChallengeResponse::StartWorker()
{
	m_workerStop.store(false);
	m_worker = std::thread([this] { WorkerLoop(); });
}

void ChallengeResponse::StopWorker()
{
	{
		std::lock_guard<std::mutex> lk(m_jobMutex);
		m_workerStop.store(true);
	}
	m_jobCv.notify_all();
	if (m_worker.joinable()) m_worker.join();
}

void ChallengeResponse::WorkerLoop()
{
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

	while (true) {
		std::function<void()> job;
		{
			std::unique_lock<std::mutex> lk(m_jobMutex);
			m_jobCv.wait(lk, [this] { return !m_jobQueue.empty() || m_workerStop.load(); });
			if (m_workerStop.load() && m_jobQueue.empty()) return;
			job = std::move(m_jobQueue.front());
			m_jobQueue.pop();
		}
		// Match prior detached-thread behaviour: swallow exceptions, don't terminate.
		try { job(); } catch (...) { }
	}
}

void ChallengeResponse::EnqueueJob(std::function<void()> job)
{
	{
		std::lock_guard<std::mutex> lk(m_jobMutex);
		m_jobQueue.push(std::move(job));
	}
	m_jobCv.notify_one();
}


#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
ChallengeResponse *ChallengeResponse::GetInstance()
{
	if (!m_instance) {
		m_instance.reset(new ChallengeResponse());
	}
	return m_instance.get();
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::SnapshotFeatureMap()
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	const int N = taPtr->FeatureMapSizeX * taPtr->FeatureMapSizeY;
	std::shared_ptr<FeatureStruct[]> array(new FeatureStruct[N]);

	std::memcpy(array.get(), taPtr->FeatureMap, N * sizeof(FeatureStruct));

	m_featureMapSnapshot = array;
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::SnapshotModules()
{
	HMODULE hModule = NULL;

	// this process (ie TotalA.exe)
	hModule = GetModuleHandle(NULL);
	SnapshotModule(hModule);

	// this dll
	GetModuleHandleEx(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCSTR>(&ChallengeResponseUpdateProc), &hModule);
	SnapshotModule(hModule);

	// all dlls loaded from current working directory
	std::vector<std::string> modules = GetModulePaths();

	// The outermost wrapper of DPlayX.dll
	// Will be the patchloader if the patchloader is being used,
	// otherwise it'll be the recorder.
	std::string DPlayXOutermostWrapper((const char*)0x4ff9e4);
	for (auto it = modules.begin(); it != modules.end(); ++it) {
		std::string path = *it;
		if (endsWith(toLowerCase(path), toLowerCase("\\" + DPlayXOutermostWrapper))) {
			SnapshotFile(path.c_str());
			modules.erase(it);
			break;
		}
	}

	for (auto it = modules.begin(); it != modules.end(); ++it) {
		std::string path = *it;
		if (endsWith(toLowerCase(path), "playx.dll")) {		// inner wrappers (ie the recorder if a patchloader is being used)
			SnapshotFile(path.c_str());
		}
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::SnapshotModule(HMODULE hModule)
{
	CHAR moduleFileName[MAX_PATH];
	GetModuleFileNameEx(GetCurrentProcess(), hModule, moduleFileName, MAX_PATH);
	SnapshotFile(moduleFileName);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::NewNonse(char* nonse, int len)
{
	for (int n = 0; n < len; n += 4) {
		unsigned x = m_rng();
		std::memcpy(&nonse[n], &x, std::min(4, len - n));
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::ComputeChallengeResponse(const char* _nonse, char* modulesHash, char* gameDataHash, bool *done, std::string* completionMessage,
	std::shared_ptr<std::vector<UnitDefStruct>> unitDefSnapshot)
{
	std::ostringstream log;
	log << "OK" << std::endl;	// don't get rid of this.  its a sentinel for successful completion

	log << "  nonse:";
	for (int i = 0; i < SHA256_DIGEST_LENGTH; ++i)
	{
		log << std::hex << std::setw(2) << std::setfill('0') << (unsigned(_nonse[i]) & 0x0ff);
	}
	log << std::endl;

	const unsigned* nonse = (const unsigned*)_nonse;
	unsigned hmacKey[] = {
		RANDOM_CODE_SEG_0, nonse[0],
		RANDOM_CODE_SEG_1, nonse[1],
		RANDOM_CODE_SEG_2, nonse[2],
		RANDOM_CODE_SEG_3, nonse[3],
		RANDOM_CODE_SEG_4, nonse[4],
		RANDOM_CODE_SEG_5, nonse[5],
		RANDOM_CODE_SEG_6, nonse[6],
		RANDOM_CODE_SEG_7, nonse[7]
	};

	try {
		HmacSha256Calculator hmacModules((unsigned char*)hmacKey, sizeof(hmacKey));
		HashModules(hmacModules, log);
		if (!hmacModules.finalize((unsigned char*)modulesHash, SHA256_DIGEST_LENGTH)) {
			std::memset(modulesHash, 0, SHA256_DIGEST_LENGTH);
		}

		HmacSha256Calculator hmacGameData((unsigned char*)hmacKey, sizeof(hmacKey));
		// Include the active build-time gameplay rule in game-data verification.
		// Keep the disabled hash unchanged; enabled peers hash the same rule tag.
		if (AlliedProjectileCollision::IsInstalled())
		{
			const unsigned char rule[] = "AlliedProjectileCollision:1";
			hmacGameData.processChunk(rule, sizeof(rule) - 1);
			log << "  AlliedProjectileCollision:1" << std::endl;
		}
		HashWeapons(hmacGameData);
		log << "  weapons:" << hmacGameData << std::endl;
		HashFeatures(hmacGameData);
		log << "  features:" << hmacGameData << std::endl;
		HashUnits(hmacGameData, unitDefSnapshot.get());
		log << "  units:" << hmacGameData << std::endl;
		HashGamingState(hmacGameData);
		log << "  gamingstate:" << hmacGameData << std::endl;
		HashMapSnapshot(hmacGameData);
		log << "  map:" << hmacGameData << std::endl;
		if (!hmacGameData.finalize((unsigned char*)gameDataHash, SHA256_DIGEST_LENGTH)) {
			std::memset(gameDataHash, 0, SHA256_DIGEST_LENGTH);
		}
		if (completionMessage)
		{
			*completionMessage = log.str();
		}
	}
	catch (std::exception& e) {
		std::string errorMessage;
		DWORD errorMessageID = GetLastError();
		if (errorMessageID != 0) {
			LPSTR messageBuffer = nullptr;
			size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
				NULL, errorMessageID, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&messageBuffer, 0, NULL);
			errorMessage = std::string(messageBuffer, size);
			LocalFree(messageBuffer);
		}
		if (completionMessage)
		{
			*completionMessage = std::string("ERROR: ") + e.what() + ": " + errorMessage;
		}
	}
	if (done)
	{
		*done = true;
	}
}
#pragma code_seg(pop)

void ChallengeResponse::RequestReply(unsigned dpid, const char* nonce)
{
	if (!FindPlayerByDPID(dpid))
		return;		// nobody to reply to
	m_requests.DropIf([](unsigned waiting) { return !FindPlayerByDPID(waiting); });
	m_requests.Request(dpid, nonce);
}

// Runs on the main thread at every tick, so requests that arrive while this machine still loads wait
// until there is a game to hash.
void ChallengeResponse::StartRequestedReplies(int gameTime)
{
	if (m_requests.Tick(gameTime))
		m_challengeResponseReplyQueue.clear();	// the previous game's; a running job keeps its own reference
	if (gameTime >= REPLY_UNTIL)
	{
		m_requests.DropAll();
		return;
	}
	if (!HasFeatureMapSnapshot())
		return;

	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	const unsigned fromDpid = taPtr->Players[taPtr->LocalHumanPlayer_PlayerID].DirectPlayID;
	unsigned toDpid;
	PeerMessage::ChallengeBook::Nonce nonce;
	std::shared_ptr<std::vector<UnitDefStruct>> unitDefSnapshot;		// one for all: the jobs only read it
	while (m_requests.Next(toDpid, nonce))
	{
		IDDrawSurface::OutptFmtTxt("[ChallengeResponse] answering the request of dpid=%u(%x)", toDpid, toDpid);
		auto reply = std::make_shared<ComputeChallengeResponseResult>(fromDpid, toDpid, nonce.data(), unsigned(nonce.size()));
		InitChallengeResponseMessage(reply->results[0], ChallengeResponseCommand::ChallengeHashReplyModules);
		InitChallengeResponseMessage(reply->results[1], ChallengeResponseCommand::ChallengeHashReplyGameData);
		m_challengeResponseReplyQueue.push_back(reply);

		// Snapshot UnitDef on the main thread BEFORE detaching so the hash
		// thread reads pristine values regardless of any rotation swap that
		// happens to be in flight. Captured under shared_ptr so the lambda
		// keeps the buffer alive until the hash completes.
		if (!unitDefSnapshot)
		{
			unitDefSnapshot = std::make_shared<std::vector<UnitDefStruct>>();
			PROFILE_SCOPE("CR.CaptureUnitDefSnapshot");
			if (CUnitRotate* rot = CUnitRotate::GetInstance())
				rot->CaptureUnitDefSnapshot(*unitDefSnapshot);
		}

#ifdef MULTITHREADED
		EnqueueJob([reply, unitDefSnapshot]() {
#endif
			ChallengeResponse::GetInstance()->ComputeChallengeResponse(
				reply->nonse,
				reply->results[0].data,
				reply->results[1].data,
				&reply->ready,
				&reply->completionMessage,
				unitDefSnapshot
			);
#ifdef MULTITHREADED
		});
#endif
	}
}

bool ChallengeResponse::AllowVersionReport(ChallengeResponseCommand command)
{
	if (command < ChallengeResponseCommand::TDrawVersionRequest || command > ChallengeResponseCommand::AllVersionRequest)
		return true;
	return m_versionReports[int(command)].Allow(GetTickCount(), 1000);
}

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::InitPlayerResponse(unsigned dpid, char *nonse, int len)
{
	PROFILE_SCOPE("CR.InitPlayerResponse");
	auto& r = m_responses[dpid];
	r.ourHashesComputed = r.modulesResponseReceived = r.gameDataResponseReceived = false;
	std::memset(r.nonse, 0, sizeof(r.nonse));
	std::memset(r.modulesResponse, 0, sizeof(r.modulesResponse));
	std::memset(r.gameDataResponse, 0, sizeof(r.gameDataResponse));
	std::memcpy(r.nonse, nonse, std::min(sizeof(r.nonse), unsigned(len)));

	// Capture pristine UnitDef on the main thread before the hash thread
	// can race with any rotation swap. See HandleChallengeResponsePacket.
	auto unitDefSnapshot = std::make_shared<std::vector<UnitDefStruct>>();
	{
		PROFILE_SCOPE("CR.CaptureUnitDefSnapshot");
		if (CUnitRotate* rot = CUnitRotate::GetInstance())
			rot->CaptureUnitDefSnapshot(*unitDefSnapshot);
	}

#ifdef MULTITHREADED
	EnqueueJob([this, &r, unitDefSnapshot]() {
#endif
		ComputeChallengeResponse(r.nonse, r.ourModulesHash, r.ourGameDataHash, &r.ourHashesComputed, &r.completionMessage, unitDefSnapshot);
#ifdef MULTITHREADED
	});
#endif
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::SetPlayerModulesResponse(unsigned dpid, const char* hash, int len)
{
	if (m_responses.count(dpid) == 0u)
	{
		IDDrawSurface::OutptFmtTxt("[SetPlayerModulesResponse] response not initialised for dpid=%u(%x)!", dpid, dpid);
		return;		// we asked him nothing, so there is nothing to compare it with
	}
	auto& r = m_responses[dpid];
	r.modulesResponseReceived = true;
	std::memcpy(r.modulesResponse, hash, std::min(sizeof(r.modulesResponse), unsigned(len)));
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::SetPlayerGameDataResponse(unsigned dpid, const char* hash, int len)
{
	if (m_responses.count(dpid) == 0u)
	{
		IDDrawSurface::OutptFmtTxt("[SetPlayerGameDataResponse] response not initialised for dpid=%u(%x)!", dpid, dpid);
		return;		// we asked him nothing, so there is nothing to compare it with
	}
	auto& r = m_responses[dpid];
	r.gameDataResponseReceived = true;
	std::memcpy(r.gameDataResponse, hash, std::min(sizeof(r.gameDataResponse), unsigned(len)));
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
int ChallengeResponse::VerifyResponses(bool logEnable)
{
	static const unsigned MAX_NAME = 12u;
	int verificationIssueCount = 0;
	std::vector<std::string> warnings;
	std::ostringstream logstream;
	for (auto it = m_responses.begin(); it != m_responses.end(); ++it)
	{
		unsigned dpid = it->first;
		auto& r = it->second;
		PlayerStruct* player = FindPlayerByDPID(dpid);
		std::string name = player ? player->Name : std::to_string(dpid);
		if (name.length() > MAX_NAME) {
			name = name.substr(0, MAX_NAME);
		}

		bool modulesCompareOk = !std::memcmp(r.modulesResponse, r.ourModulesHash, sizeof(r.modulesResponse));
		bool gameDataCompareOk = !std::memcmp(r.gameDataResponse, r.ourGameDataHash, sizeof(r.gameDataResponse));

		std::ostringstream ss;
		if (!r.ourHashesComputed) {
			ss << std::setw(12) << std::right << name << ": we haven't computed the expected hashes yet ...";
		}
		else
		{
			if (!r.gameDataResponseReceived && !r.modulesResponseReceived) {
				ss << std::setw(12) << std::right << name << ": has not replied to verification queries ...";
			}
			else if (!r.modulesResponseReceived) {
				ss << std::setw(12) << std::right << name << ": has not replied to dll/exe verification query ...";
			}
			else if (!r.gameDataResponseReceived) {
				ss << std::setw(12) << std::right << name << ": has not replied to game data verification query ...";
			}
			else if (!modulesCompareOk) {
				ss << std::setw(12) << std::right << name << ": fails dll/exe verification!";

				logstream << ss.str() << std::endl;
				logstream << "Hash response expected by us:" << std::endl;
				logstream << r.completionMessage << std::endl;
			}
			else if (!gameDataCompareOk) {
				ss << std::setw(12) << std::right << name << ": fails game data verification!";
			}
		}

		std::string text = ss.str();
		if (!text.empty()) {
			warnings.push_back(text);
			IDDrawSurface::OutptFmtTxt("[ChallengeResponse::VerifyResponses] %s", text.c_str());
			++verificationIssueCount;
		}
	}

	if (verificationIssueCount > 0) {
		warnings.push_back("VERCHECK REPORT");

		if (logEnable)
		{
			logstream << "Our hash responses (sent to peers) were:" << std::endl;
			for (auto cr : ChallengeResponse::GetInstance()->m_challengeResponseReplyQueue)
			{
				logstream << cr->completionMessage << std::endl;
			}

			// Defer ErrorLog file I/O to the worker — synchronous LogAll
			// costs 60-200ms on the main thread. ~10% of production games
			// hit this branch via false-positive mismatch.
			std::string logBody = logstream.str();
			ChallengeResponse* self = ChallengeResponse::GetInstance();
			self->EnqueueJob([self, logBody = std::move(logBody)]() {
				{
					std::ofstream fs("ErrorLog.txt", std::ios::app);
					fs << logBody;
				}
				self->LogAll("ErrorLog.txt");
			});
		}
	}

	HudNotifications::GetInstance()->SetLines("challenge", std::move(warnings));
	return verificationIssueCount;
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::HashModules(HmacSha256Calculator& hmac, std::ostream &log)
{
	std::size_t M = m_moduleInitialDiskSnapshots.size();
	for (std::size_t m = 0u; m < M; ++m) {
		log << "  " << m_moduleInitialDiskSnapshotFilenames[m] << ":";
		hmac.processChunk(m_moduleInitialDiskSnapshots[m]->data(), m_moduleInitialDiskSnapshots[m]->size());
		log << hmac << std::endl;
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::HashWeapons(HmacSha256Calculator& hmac)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	std::vector<bool> usedWeapons = getUsedWeaponIds();
	for (int n = 0; n < 256; ++n) {
		WeaponStruct* w = &taPtr->Weapons[n];
		if (w->WeaponName[0] != '\0' && usedWeapons[n]) {
			hmac.processChunk((unsigned char*)&w->Damage, 16);
			hmac.processChunk((unsigned char*)&w->ID, 1);
			hmac.processChunk((unsigned char*)&w->WeaponTypeMask, 4);
		}
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::HashFeatures(HmacSha256Calculator& hmac)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	for (int n = 0; n < taPtr->NumFeatureDefs; ++n) {
		FeatureDefStruct* f = &taPtr->FeatureDef[n];
		hmac.processChunk((unsigned char*)&f->FootprintX, 2);
		hmac.processChunk((unsigned char*)&f->FootprintZ, 2);
		if (f->BurnWeapon) hmac.processChunk(&f->BurnWeapon->ID, 1);
		hmac.processChunk((unsigned char*)&f->SparkTime, 2);
		hmac.processChunk((unsigned char*)&f->Damage, 2);
		hmac.processChunk((unsigned char*)&f->Energy, 4);
		hmac.processChunk((unsigned char*)&f->Metal, 4);
		hmac.processChunk((unsigned char*)&f->Height, 1);
		short fm = f->FeatureMask & FEATURE_MASK;
		hmac.processChunk((unsigned char*)&fm, 2);
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::HashUnits(HmacSha256Calculator& hmac, const std::vector<UnitDefStruct>* unitDefSnapshot)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	// Read from the caller-supplied pristine snapshot when present; falling
	// back to live memory only when no snapshot was passed (no rotation
	// feature in play). The snapshot was captured on the main thread before
	// this hash thread was spawned (see ChallengeResponse spawn sites), so
	// the read is race-free regardless of any in-flight rotation swap.
	const UnitDefStruct* unitArray = unitDefSnapshot
		? unitDefSnapshot->data() : taPtr->UnitDef;
	const unsigned unitCount = unitDefSnapshot
		? static_cast<unsigned>(unitDefSnapshot->size()) : taPtr->UNITINFOCount;
	for (unsigned n = 0u; n < unitCount; ++n) {
		const UnitDefStruct* u = &unitArray[n];
		if (u->buildLimit != 0) {
			hmac.processChunk((unsigned char*)&u->FootX, 4);
			if (u->YardMap) hmac.processChunk((unsigned char*)u->YardMap, u->FootX * u->FootY);
			int buildLimit = u->buildLimit == -1 ? taPtr->PlayerUnitsNumber_Skim : u->buildLimit;
			hmac.processChunk((unsigned char*)&buildLimit, 4);
			hmac.processChunk((unsigned char*)&u->__X_Width, (char*)&u->cobDataPtr - (char*)&u->__X_Width);
			hmac.processChunk((unsigned char*)&u->lRawSpeed_maxvelocity, (char*)&u->weapon1 - (char*)&u->lRawSpeed_maxvelocity);
			if (u->weapon1) hmac.processChunk((unsigned char*)&u->weapon1->ID, 1);
			if (u->weapon2) hmac.processChunk((unsigned char*)&u->weapon2->ID, 1);
			if (u->weapon3) hmac.processChunk((unsigned char*)&u->weapon3->ID, 1);
			if (u->ExplodeAs) hmac.processChunk((unsigned char*)&u->ExplodeAs->ID, 1);
			if (u->SelfeDestructAs) hmac.processChunk((unsigned char*)&u->SelfeDestructAs->ID, 1);
			hmac.processChunk((unsigned char*)&u->nMaxHP, (char*)&u->ExplodeAs - (char*)&u->nMaxHP);
			hmac.processChunk((unsigned char*)&u->maxslope, (char*)&u->GUINum - (char*)&u->maxslope);
			hmac.processChunk((unsigned char*)&u->bmcode, 1);
			hmac.processChunk((unsigned char*)&u->UnitTypeMask_0, 2 * sizeof(long));
			if (u->cobDataPtr) {
				CobHeader* c = u->cobDataPtr;
				hmac.processChunk((unsigned char*)&c->Version, sizeof(c->Version));
				hmac.processChunk((unsigned char*)&c->StaticVariablesCount, sizeof(c->StaticVariablesCount));
				hmac.processChunk(c->ByteCodeStart, c->BytecodeLength);
				for (int i = 0; i < c->MethodCount; ++i) {
					hmac.processChunk((unsigned char*)&c->MethodEntryPoints[i], 4);
					hmac.processChunk((unsigned char*)c->MethodNameOffsets[i], std::strlen(c->MethodNameOffsets[i]));
				}
				for (int i = 0; i < c->PieceCount; ++i) {
					hmac.processChunk((unsigned char*)c->PieceNameOffsets[i], std::strlen(c->PieceNameOffsets[i]));
				}
			}
		}
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::HashGamingState(HmacSha256Calculator& hmac)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	GameingState* g = taPtr->GameingState_Ptr;

	hmac.processChunk((unsigned char*)&g->surfaceMetal, (char*)&g->schemaInfo[0] - (char*)&g->surfaceMetal);
	hmac.processChunk((unsigned char*)&taPtr->MinWindSpeed, (char*)&taPtr->data16 - (char*)&taPtr->MinWindSpeed);
	hmac.processChunk((unsigned char*)&taPtr->SeaLevel, 1);
	hmac.processChunk((unsigned char*)&taPtr->mapDebugMode, 1);
	hmac.processChunk((unsigned char*)&taPtr->WindSpeedHardLimit, 4);
	unsigned short losType = taPtr->LosType & LOS_TYPE_MASK;
	hmac.processChunk((unsigned char*)&losType, 2);
	hmac.processChunk((unsigned char*)&taPtr->PlayerUnitsNumber_Skim, 2);
	hmac.processChunk((unsigned char*)&taPtr->MaxUnitNumberPerPlayer, 2);
	unsigned short softwareDebugMode = taPtr->SoftwareDebugMode & SOFTWARE_DEBUG_MODE_MASK;
	hmac.processChunk((unsigned char*)&softwareDebugMode, 2);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::HashMapSnapshot(HmacSha256Calculator& hmac)
{
	// Skip last row/column: TA leaves min/maxHeight2x2 uninitialised there
	// (Map_RecomputeTileHeightRange clamps), and on lava maps LoadMap_PLOT3
	// propagates that into FeatureDefIndex, diverging between Wine and Windows.
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	const int W = taPtr->FeatureMapSizeX;
	const int H = taPtr->FeatureMapSizeY;
	for (int y = 0; y < H - 1; ++y) {
		for (int x = 0; x < W - 1; ++x) {
			FeatureStruct* f = &m_featureMapSnapshot.get()[y * W + x];
			hmac.processChunk((unsigned char*)&f->height, 1);
			if (f->FeatureDefIndex == 0x0fffe)
			{
				hmac.processChunk((unsigned char*)&f->MetalValue, (char*)&f->field_0c - (char*)&f->MetalValue);
			}
			else
			{
				hmac.processChunk((unsigned char*)&f->MetalValue, (char*)&f->FeatureDefDy - (char*)&f->MetalValue);
			}
		}
	}
}
#pragma code_seg(pop)



#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::vector<std::string> ChallengeResponse::GetModulePaths()
{
	std::vector<std::string> results;

	DWORD processId = GetCurrentProcessId();
	HANDLE processHandle = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, processId);
	if (processHandle != NULL) {
		HMODULE modules[1024];
		DWORD needed;
		if (EnumProcessModules(processHandle, modules, sizeof(modules), &needed)) {
			TCHAR processPath[MAX_PATH];
			// Ask for the exe by its module handle, not nullptr: nullptr yields the resolved path
			// (subst drives, links), which then matches none of the dll paths below.
			if (GetModuleFileNameEx(processHandle, GetModuleHandle(NULL), processPath, MAX_PATH)) {
				std::string currentProcessPath(processPath);
				std::string currentProcessDirectory = currentProcessPath.substr(0, currentProcessPath.find_last_of("\\"));
				for (DWORD i = 0; i < (needed / sizeof(HMODULE)); i++) {
					TCHAR modulePath[MAX_PATH];
					if (GetModuleFileNameEx(processHandle, modules[i], modulePath, MAX_PATH)) {
						std::string moduleDirectory = std::string(modulePath).substr(0, std::string(modulePath).find_last_of("\\"));
						if (toLowerCase(currentProcessDirectory) == toLowerCase(moduleDirectory)) {
							results.push_back(modulePath);
						}
					}
				}
			}
		}
		CloseHandle(processHandle);
	}

	return results;
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::SnapshotFile(const char* moduleFileName)
{
	std::ifstream file(moduleFileName, std::ios::binary);
	if (!file.is_open()) {
		IDDrawSurface::OutptFmtTxt("[ChallengeResponse::SnapshotFile] Unable to add %s to snapshot list because !file.is_open()", moduleFileName);
		return;
	}

	file.seekg(0, std::ios::end);
	std::streamsize fileSize = file.tellg();
	file.seekg(0, std::ios::beg);

	std::shared_ptr<std::vector<unsigned char> > moduleOnDisk(new std::vector<unsigned char>(fileSize));
	if (!file.read(reinterpret_cast<char*>(moduleOnDisk->data()), fileSize)) {
		IDDrawSurface::OutptFmtTxt("[ChallengeResponse::SnapshotFile] Unable to add %s to snapshot list because !file.read()", moduleFileName);
		return;
	}

	m_moduleInitialDiskSnapshots.push_back(moduleOnDisk);
	m_moduleInitialDiskSnapshotFilenames.push_back(moduleFileName);
	IDDrawSurface::OutptFmtTxt("[ChallengeResponse::SnapshotFile] Added %s to snapshot list", moduleFileName);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::LogWeapons(const std::string& filename)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	std::ofstream fs(filename, std::ios::app);
	fs << "========== Weapons:\n";
	fs << "n,ID,name,damage,AEO,edgeeffectiveness,range,data5,coverage,weapontypemask\n";
	std::vector<bool> usedWeapons = getUsedWeaponIds();
	for (int n = 0; n < 256; ++n) {
		WeaponStruct* w = &taPtr->Weapons[n];
		if (w->WeaponName[0] != '\0' && usedWeapons[n]) {
			fs << n << ',' << int(w->ID) << ',' << w->WeaponName << ',' << w->Damage << ',' << w->AOE << ',' << w->EdgeEffectivnes << ',' 
				<< w->Range << ',' << w->data5 << ',' << w->coverage << ',' << w->WeaponTypeMask << '\n';
		}
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::LogFeatures(const std::string& filename)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	std::ofstream fs(filename, std::ios::app);
	fs << "========== Features:\n";
	fs << "n,name,footx,footz,burnweapon,sparktime,damage,energy,metal,height,featuremask\n";
	for (int n = 0; n < taPtr->NumFeatureDefs; ++n) {
		FeatureDefStruct* f = &taPtr->FeatureDef[n];
		fs << n << ',' << f->Name << ',' << f->FootprintX << ',' << f->FootprintZ << ',';
		if (f->BurnWeapon)
			fs << int(f->BurnWeapon->ID) << ',';
		else
			fs << "NULL,";
		fs << f->SparkTime << ',' << f->Damage << ',' << f->Energy << ',' << f->Metal << ',' << int(f->Height) << ',' << (f->FeatureMask & FEATURE_MASK) << '\n';
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
// Two callers, two incompatible definitions of "correct" — hence the flag:
//
//   stableAcrossGames == false  (LogAll -> ErrorLog.txt)
//     Diagnostic companion to the anticheat. HashUnits normalises buildLimit
//     -1 to PlayerUnitsNumber_Skim before hashing (df16e45, "Anticheat
//     tolerates buildUnitLimit -1 versus 1500") and hashes the raw corpse
//     index, so this log must do exactly the same or diffing two players'
//     logs shows differences the HMAC deliberately tolerates.
//
//   stableAcrossGames == true   (DumpUnitDefsForRecovery)
//     Per-mod corpus keyed by unitsHash. Anything that varies with the map or
//     the lobby settings is noise here: PlayerUnitsNumber_Skim is the game's
//     unit-limit setting, and corpse indexes the per-map FeatureDef table, so
//     both make two dumps of one mod version compare unequal.
void ChallengeResponse::LogUnits(const std::string &filename, bool stableAcrossGames)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	std::ofstream fs(filename, std::ios::app);

	auto corpseName = [taPtr](unsigned short idx) -> std::string {
		if (taPtr->FeatureDef == nullptr || int(idx) >= taPtr->NumFeatureDefs) {
			return std::string();
		}
		const char* name = taPtr->FeatureDef[idx].Name;
		return std::string(name, ::strnlen(name, sizeof(taPtr->FeatureDef[idx].Name)));
	};

	fs << "========== Units:\n";
	fs << "n,ID,name,unitname,objectname,buildlimit,footx,footy,_xwidth,xwidth,"
		"data7,ywidith,_ywidth,data8,_zwidth,zwidth,data9,data10,"
		"data11,data12,data13,buildcostenergy,buildcostmetal,maxvelocity,data15,data16,"
		"acceleration,bankscale,pitchscale,damagemodifier,moverate1,moverate2,movementclass,turnrate,"
		"corpse,maxwaterdepth,minwaterdepth,energymake,energyuse,metalmake,extractsmetal,windgenerator,"
		"tidalgenerator,cloakcost,cloakcostmoving,energystorage,metalstorage,buildtime,"
		"yardmap,"
		"weapon1name,weapon1id,"
		"weapon2name,weapon2id,"
		"weapon3name,weapon3id,"
		"maxhp,data8,workertime,healtime,sightdistance,radardistance,sonardistance,mincloakdistance,"
		"radardistancejam,sonardistancejam,nbuilddistance,builddistance,nmaneuverleashlength,attackrunlength,kamikazedistance,sortbias,"
		"cruisealt,maxslope,badslope,transportsize,transportcapacity,waterline,makesmetal,"
		"bmcode,mask0,mask1,"
		"cobcrc32,"
		// The two CRCs TA puts in its 0x1a sub-2 sync packets. Emitted so the
		// compiler's unitsHash can be recomputed offline from this file
		// (see ComputeUnitDataHash) without another game or another build.
		"crcfbi,crcall,crcweapons\n";

	for (unsigned n = 0u; n < taPtr->UNITINFOCount; ++n) {
		UnitDefStruct* u = &taPtr->UnitDef[n];
		int buildLimit = (!stableAcrossGames && u->buildLimit == -1)
			? taPtr->PlayerUnitsNumber_Skim : u->buildLimit;
		fs << n << ',' << u->UnitTypeID << ',' << u->Name << ',' << u->UnitName << ',' << u->ObjectName << ',' << buildLimit << ',' << u->FootX << ',' << u->FootY << ',' << u->__X_Width << ',' << u->X_Width << ','
			<< u->data_7 << ',' << u->Y_Width << ',' << u->__Y_Width << ',' << u->data8 << ',' << u->__Z_Width << ',' << u->Z_Width << ',' << u->data_9 << ',' << u->data_10 << ','
			<< u->data_11 << ',' << u->data_12 << ',' << u->data_13 << ',' << u->buildcostenergy << ',' << u->buildcostmetal << ',' << u->lRawSpeed_maxvelocity << ',' << u->data_15 << ',' << u->brakerate << ','
			<< u->cceleration << ',' << u->bankscale << ',' << u->pitchscale << ',' << u->damagemodifier << ',' << u->moverate1 << ',' << u->moverate2 << ',' << u->movementclass << ',' << u->turnrate << ','
			<< (stableAcrossGames ? corpseName(u->corpse) : std::to_string(u->corpse)) << ',' << u->maxwaterdepth << ',' << u->minwaterdepth << ',' << u->energymake << ',' << u->energyuse << ',' << u->metalmake << ',' << u->extractsmetal << ',' << u->windgenerator << ','
			<< u->tidalgenerator << ',' << u->cloakcost << ',' << u->cloakcostmoving << ',' << u->energystorage << ',' << u->metalstorage << ',' << u->buildtime << ',';

		if (u->YardMap) {
			for (int i = 0; i < u->FootX * u->FootY; ++i) {
				fs << int(u->YardMap[i]);
				if (i + 1 < u->FootX * u->FootY) {
					fs << ' ';
				}
			}
			fs << ',';
		}
		else {
			fs << "NULL,";
		}

		if (u->weapon1 && u->weapon1->WeaponName)
			fs << u->weapon1->WeaponName << ',' << int(u->weapon1->ID) << ',';
		else
			fs << "NULL,NULL,";

		if (u->weapon2 && u->weapon2->WeaponName)
			fs << u->weapon2->WeaponName << ',' << int(u->weapon2->ID) << ',';
		else
			fs << "NULL,NULL,";

		if (u->weapon3 && u->weapon3->WeaponName)
			fs << u->weapon3->WeaponName << ',' << int(u->weapon3->ID) << ',';
		else
			fs << "NULL,NULL,";
		fs
			<< u->nMaxHP << ',' << u->data8 << ',' << u->nWorkerTime << ',' << u->nHealTime << ',' << u->nSightDistance << ',' << u->nRadarDistance << ',' << u->nSonarDistance << ',' << u->mincloakdistance << ','
			<< u->radardistancejam << ',' << u->sonardistancejam << ',' << u->nBuildDistance << ',' << u->builddistance << ',' << u->nManeuverLeashLength << ',' << u->attackrunlength << ',' << u->kamikazedistance << ',' << u->sortbias << ','
			<< u->cruisealt << ',' << int(u->maxslope) << ',' << int(u->badslope) << ',' << int(u->transportsize) << ',' << int(u->transportcapacity) << ',' << int(u->waterline) << ',' << int(u->makesmetal) << ','
			<< int(u->bmcode) << ',' << u->UnitTypeMask_0 << ',' << u->UnitTypeMask_1 << ',';

		if (u->cobDataPtr) {
			CobHeader* c = u->cobDataPtr;
			unsigned crc = -1;
			m_crc.PartialCRC(&crc, (unsigned char*)&c->Version, sizeof(c->Version));
			m_crc.PartialCRC(&crc, (unsigned char*)&c->Version, sizeof(c->Version));
			m_crc.PartialCRC(&crc, (unsigned char*)&c->StaticVariablesCount, sizeof(c->StaticVariablesCount));
			m_crc.PartialCRC(&crc, c->ByteCodeStart, c->BytecodeLength);
			for (int i = 0; i < c->MethodCount; ++i) {
				m_crc.PartialCRC(&crc, (unsigned char*)&c->MethodEntryPoints[i], 4);
				m_crc.PartialCRC(&crc, (unsigned char*)c->MethodNameOffsets[i], std::strlen(c->MethodNameOffsets[i]));
			}
			for (int i = 0; i < c->PieceCount; ++i) {
				m_crc.PartialCRC(&crc, (unsigned char*)c->PieceNameOffsets[i], std::strlen(c->PieceNameOffsets[i]));
			}
			crc ^= -1;
			fs << crc;
		}
		fs << ',' << u->CRC_FBI << ',' << u->CRC_all << ',' << u->CRC_weapons;
		fs << '\n';
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::LogGamingState(const std::string& filename)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	GameingState* g = taPtr->GameingState_Ptr;

	std::ofstream fs(filename, std::ios::app);
	fs << "========== GamingState:\n";
	fs << "surfacemetal,minwind_gs,maxwind_gs,gravity_gs,tidal_gs,islava,"
		<< "minwind,maxwind,gravity,tidal,"
		<< "sealevel,mapdebugmode,"
		<< "windspeedlimit,lostype,playerunitsnumber_skim,maxunitnumberperplayer,softwaredebugmode\n";

	fs << g->surfaceMetal << ',' << g->minWindSpeed << ',' << g->maxWindSpeed << ',' << g->gravity << ',' << g->tidalStrength << ',' << g->isLavaMap << ','
		<< taPtr->MinWindSpeed << ',' << taPtr->MaxWindSpeed << ',' << taPtr->Gravity << ',' << taPtr->TidalStrength << ','
		<< int(taPtr->SeaLevel) << ',' << int(taPtr->mapDebugMode) << ','
		<< taPtr->WindSpeedHardLimit << ',' << (taPtr->LosType & LOS_TYPE_MASK) << ',' << taPtr->PlayerUnitsNumber_Skim << ',' << taPtr->MaxUnitNumberPerPlayer << ',' << (taPtr->SoftwareDebugMode & SOFTWARE_DEBUG_MODE_MASK) << '\n';
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::LogMapSnapshot(const std::string& filename)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	std::ofstream fs(filename, std::ios::app);
	fs << "========== Map:\n";
	fs << "n,x,y,height,metal,feature,fddy,fddx\n";
	const int N = taPtr->FeatureMapSizeX * taPtr->FeatureMapSizeY;
	for (int n = 0; n < N; ++n) {
		FeatureStruct* f = &m_featureMapSnapshot.get()[n];
		int x = n % taPtr->FeatureMapSizeX;
		int y = n / taPtr->FeatureMapSizeX;
		int dx = f->FeatureDefIndex == 0x0fffe ? int(f->FeatureDefDx) : 0;
		int dy = f->FeatureDefIndex == 0x0fffe ? int(f->FeatureDefDy) : 0;
		fs << n << ',' << x << ',' << y << ',' <<
			int(f->height) << ',' << int(f->MetalValue) << ',' << f->FeatureDefIndex << ',' << dx << ',' << dy << '\n';
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::LogAll(const std::string& filename)
{
	LogWeapons(filename);
	LogFeatures(filename);
	LogUnits(filename);
	LogGamingState(filename);
	LogGameFileLookup(filename);
#if defined(TDRAW_DUMP_MAP_ON_ERROR) && TDRAW_DUMP_MAP_ON_ERROR
	LogMapSnapshot(filename);
#endif
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::DumpUnitDefsForRecovery(const std::string& filename)
{
	// LogUnits opens the file in append mode; truncate first so each process
	// produces a clean, self-contained dump.
	{ std::ofstream truncate(filename, std::ios::trunc); }
	LogUnits(filename, /*stableAcrossGames*/ true);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
// Reproduce gpgnet4ta's UnitDataRepo::hash() + MD5 (tapacket/UnitDataRepo.cpp,
// tareplay/TaDemoCompiler.cpp:63 getUnitDataHash) without seeing a single packet.
//
// The compiler builds its digest from the 0x1a UNIT_DATA sync packets: sub-2
// carries (CRC_FBI, CRC_all) per unit, sub-3 carries the enabled flag, and both
// land in a std::map keyed by (sub, id) — so the sub-3 pass walks units in
// ascending CRC_FBI order and feeds the little-endian uint32 (CRC_FBI + CRC_all)
// of the matching sub-2 entry into MD5.
//
// TA builds those packets straight out of UNITINFOArray (UnitRestrict, 0x0046d860
// and the sub-2 batch loop), so we can read the same two fields from UnitDef and
// get a byte-identical digest.
//
// Returns "" — caller falls back to the old filename — when:
//   - the unit table is not loaded, or
//   - no unit has a non-zero CRC_all. That CRC is computed lazily by
//     UnitInfo_CalcScriptCRC (0x0042a610) as the sub-2 packets go out, so it is
//     all zeroes until unit sync has run. A digest over zeroes would be a
//     plausible-looking hash that matches nothing, which is worse than no name.
//
// KNOWN GAP: the compiler counts only units flagged enabled (sub-3 status
// 0x0101); we include every unit in the table because the restriction state
// lives in RESTRICTUnitList, which tdraw does not map. The two agree whenever no
// unit restrictions are in force, which is the case for TAF ranked play. If a
// restricted game ever needs to be keyed, recompute offline from the crcfbi /
// crcall columns in the CSV rather than rebuilding this.
std::string ChallengeResponse::ComputeUnitDataHash()
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	if (taPtr == nullptr || taPtr->UnitDef == nullptr || taPtr->UNITINFOCount == 0u)
	{
		return std::string();
	}

	const std::uint32_t SY_UNIT_ID = 0x92549357;

	// std::map keyed by id gives the compiler ascending-CRC_FBI order and
	// collapses duplicates; mirror both.
	std::map<std::uint32_t, std::uint32_t> crcFbiToCrcAll;
	bool anyCrcAll = false;

	// Slot 0 is the "None" placeholder; TA's own sync loop starts at 1.
	for (unsigned n = 1u; n < taPtr->UNITINFOCount; ++n)
	{
		const UnitDefStruct* u = &taPtr->UnitDef[n];
		if (u->CRC_FBI == 0u || u->CRC_FBI == SY_UNIT_ID)
		{
			continue;
		}
		crcFbiToCrcAll[u->CRC_FBI] = u->CRC_all;
		if (u->CRC_all != 0u)
		{
			anyCrcAll = true;
		}
	}

	if (!anyCrcAll || crcFbiToCrcAll.empty())
	{
		return std::string();
	}

	Md5 md5;
	for (auto it = crcFbiToCrcAll.begin(); it != crcFbiToCrcAll.end(); ++it)
	{
		// Deliberately the wrapping 32-bit sum the compiler computes, not a
		// concatenation of the two fields.
		std::uint32_t datum = it->first + it->second;
		std::uint8_t le[4] = {
			std::uint8_t(datum & 0xff),
			std::uint8_t((datum >> 8) & 0xff),
			std::uint8_t((datum >> 16) & 0xff),
			std::uint8_t((datum >> 24) & 0xff)
		};
		md5.Update(le, sizeof(le));
	}
	return md5.HexDigest();
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::vector<bool> ChallengeResponse::getUsedWeaponIds()
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	std::vector<bool> isUsed(256, false);

	for (unsigned n = 0u; n < taPtr->UNITINFOCount; ++n) {
		const UnitDefStruct* u = &taPtr->UnitDef[n];
		if (u->weapon1) isUsed[u->weapon1->ID] = true;
		if (u->weapon2) isUsed[u->weapon2->ID] = true;
		if (u->weapon3) isUsed[u->weapon3->ID] = true;
	}
	for (int n = 0; n < taPtr->NumFeatureDefs; ++n) {
		const FeatureDefStruct* f = &taPtr->FeatureDef[n];
		if (f->BurnWeapon) isUsed[f->BurnWeapon->ID] = true;
	}

	return isUsed;
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::handleBattleroomReportCommand(const std::string& str, ChallengeResponseCommand cmd)
{
	ChatText(str.c_str());

	char buffer[2][65] = { 0 };	// two 0x05 "chat" messages back-to-back

	// 1st: "chat" message
	buffer[0][0] = 0x05;
	std::memcpy(&buffer[0][1], str.c_str(), str.size());

	// 2nd: remote request message
	ChallengeResponseMessage* msg = (ChallengeResponseMessage*)&buffer[1][0];
	InitChallengeResponseMessage(*msg, cmd);

	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	unsigned fromDpid = taPtr->Players[taPtr->LocalHumanPlayer_PlayerID].DirectPlayID;
	HAPI_BroadcastMessage(fromDpid, &buffer[0][0], sizeof(buffer));
}

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::OnBattleroomCommandExeReport(const std::vector<std::string>&)
{
	auto crcAndFilename = ChallengeResponse::GetInstance()->GetTotalACrc();
	std::string str = ChallengeResponse::GetReportString(crcAndFilename, NULL);
	handleBattleroomReportCommand(str, ChallengeResponseCommand::ExeVersionRequest);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::OnBattleroomCommandTdReport(const std::vector<std::string>&)
{
	std::string versionString = ChallengeResponse::GetInstance()->GetTDrawVersionString();
	auto crcAndFilename = ChallengeResponse::GetInstance()->GetTDrawCrc();
	std::string str = ChallengeResponse::GetReportString(crcAndFilename, &versionString);
	handleBattleroomReportCommand(str, ChallengeResponseCommand::TDrawVersionRequest);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::OnBattleroomCommandTpReport(const std::vector<std::string>&)
{
	auto crcAndFilename = ChallengeResponse::GetInstance()->GetTPlayXCrc();
	std::string str = ChallengeResponse::GetReportString(crcAndFilename, NULL);
	handleBattleroomReportCommand(str, ChallengeResponseCommand::TPlayVersionRequest);
}
#pragma code_seg(pop)


#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::OnBattleroomCommandGp3Report(const std::vector<std::string>&)
{
	auto crcAndFilename = ChallengeResponse::GetInstance()->GetGp3Crc();
	std::string str = ChallengeResponse::GetReportString(crcAndFilename, NULL);
	handleBattleroomReportCommand(str, ChallengeResponseCommand::Gp3VersionRequest);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::OnBattleroomCommandCrcReport(const std::vector<std::string>&)
{
	std::string str = ChallengeResponse::GetInstance()->GetAllReportString();
	handleBattleroomReportCommand(str, ChallengeResponseCommand::AllVersionRequest);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::string ChallengeResponse::GetTDrawVersionString()
{
	std::string tDrawVersion("<unknown>");
	{
		HRSRC hResInfo = FindResource(HInstance, MAKEINTRESOURCE(VS_VERSION_INFO), RT_VERSION);
		if (hResInfo == NULL) {
			IDDrawSurface::OutptTxt("hResInfo NULL");
			return tDrawVersion;
		}

		HGLOBAL hResData = LoadResource(HInstance, hResInfo);
		if (hResData == NULL) {
			IDDrawSurface::OutptTxt("hResData NULL");
			return tDrawVersion;
		}

		LPVOID lpResData = LockResource(hResData);
		if (lpResData == NULL) {
			IDDrawSurface::OutptTxt("lpResData NULL");
			return tDrawVersion;
		}

		VS_FIXEDFILEINFO* pFileInfo = nullptr;
		UINT dwFileInfoSize = 0;
		if (VerQueryValue(lpResData, "\\", reinterpret_cast<LPVOID*>(&pFileInfo), &dwFileInfoSize) &&
			pFileInfo != nullptr &&
			pFileInfo->dwSignature == 0xfeef04bd)
		{
			tDrawVersion =
				std::to_string((pFileInfo->dwFileVersionMS >> 16) % 2000) +
				"." + std::to_string(pFileInfo->dwFileVersionMS & 0xffff) +
				"." + std::to_string(pFileInfo->dwFileVersionLS >> 16);
		}

		FreeResource(hResData);
	}

	return tDrawVersion;
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::pair<unsigned, std::string> ChallengeResponse::GetTotalACrc()
{
	unsigned crc = 0u;
	std::string filename;
	for (unsigned n = 0u; n < m_moduleInitialDiskSnapshotFilenames.size(); ++n) {
		auto components = getFilenameComponents(m_moduleInitialDiskSnapshotFilenames[n]);
		if (toLowerCase(std::get<2>(components)) == "exe") {
			filename = std::get<1>(components) + "." + std::get<2>(components);
			crc = m_crc.FullCRC(m_moduleInitialDiskSnapshots[n]->data(), m_moduleInitialDiskSnapshots[n]->size());
			break;
		}
	}

	return std::make_pair(crc, filename);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::pair<unsigned, std::string> ChallengeResponse::GetTDrawCrc()
{
	const std::string DDrawOutermostWrapper((const char*)0x4ff618);
	unsigned crc = 0;
	std::string filename;
	//for (int n = 0; n < m_moduleInitialDiskSnapshotFilenames.size(); ++n) {
	//	auto components = getFilenameComponents(m_moduleInitialDiskSnapshotFilenames[n]);
	//	if (toLowerCase(std::get<1>(components) + "." + std::get<2>(components)) == toLowerCase(DDrawOutermostWrapper)) {
	//		filename = std::get<1>(components) + "." + std::get<2>(components);
	//		crc = m_crc.FullCRC(m_moduleInitialDiskSnapshots[n]->data(), m_moduleInitialDiskSnapshots[n]->size());
	//		break;
	//	}
	//}
	if (m_moduleInitialDiskSnapshotFilenames.size() >= 1) {
		auto components = getFilenameComponents(m_moduleInitialDiskSnapshotFilenames[1]);
		filename = std::get<1>(components) + "." + std::get<2>(components);
		crc = m_crc.FullCRC(m_moduleInitialDiskSnapshots[1]->data(), m_moduleInitialDiskSnapshots[1]->size());
	}
	return std::make_pair(crc, filename);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::pair<unsigned, std::string> ChallengeResponse::GetTPlayXCrc()
{
	const std::string DPlayXOutermostWrapper((const char*)0x4ff9e4);
	unsigned crc = 0u;
	std::string filename;
	for (unsigned n = 0u; n < m_moduleInitialDiskSnapshotFilenames.size(); ++n) {
		auto components = getFilenameComponents(m_moduleInitialDiskSnapshotFilenames[n]);
		if (toLowerCase(std::get<1>(components) + "." + std::get<2>(components)) == toLowerCase(DPlayXOutermostWrapper)) {
			filename = std::get<1>(components) + "." + std::get<2>(components);
			crc = m_crc.FullCRC(m_moduleInitialDiskSnapshots[n]->data(), m_moduleInitialDiskSnapshots[n]->size());
			break;
		}
	}
	return std::make_pair(crc, filename);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::pair<unsigned, std::string> ChallengeResponse::GetGp3Crc()
{
	unsigned crc = 0;
	std::string filename;
	{
		char buf[MAX_PATH];
		const char* format = (char*)0x5028cc;
		const char* version = (char*)0x5028d8;
		std::sprintf(buf, format, version);
		filename = buf;

		// Peers ask for this too: read the whole file again only when it has changed.
		static WIN32_FILE_ATTRIBUTE_DATA lastRead = {};
		static unsigned lastCrc = 0;
		WIN32_FILE_ATTRIBUTE_DATA now = {};
		const bool known = GetFileAttributesExA(buf, GetFileExInfoStandard, &now) != 0;
		if (known && lastRead.nFileSizeLow == now.nFileSizeLow && lastRead.nFileSizeHigh == now.nFileSizeHigh &&
			CompareFileTime(&lastRead.ftLastWriteTime, &now.ftLastWriteTime) == 0) {
			return std::make_pair(lastCrc, filename);
		}

		std::ifstream file(buf, std::ios::binary);
		if (file.is_open()) {
			file.seekg(0, std::ios::end);
			std::streamsize fileSize = file.tellg();
			file.seekg(0, std::ios::beg);

			std::vector<unsigned char> bytes(fileSize);
			if (file.read(reinterpret_cast<char*>(bytes.data()), fileSize)) {
				crc = m_crc.FullCRC(bytes.data(), fileSize);
				if (known) {
					lastRead = now;
					lastCrc = crc;
				}
			}
		}
	}
	return std::make_pair(crc, filename);
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::string ChallengeResponse::GetReportString(const std::pair<unsigned, std::string>& crcAndFilename, const std::string* optionalVersion)
{
	const unsigned crc = std::get<0>(crcAndFilename);
	const std::string& filename = std::get<1>(crcAndFilename);

	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	char buffer[100];
	if (optionalVersion) {
		std::sprintf(buffer, "*** %s uses %s %s CRC=%X",
			taPtr->Players[taPtr->LocalHumanPlayer_PlayerID].Name, filename.c_str(), optionalVersion->c_str(), crc);
	}
	else {
		std::sprintf(buffer, "*** %s uses %s CRC=%X",
			taPtr->Players[taPtr->LocalHumanPlayer_PlayerID].Name, filename.c_str(), crc);
	}

	std::string result(buffer);
	if (result.size() > 63) {
		result = result.substr(0, 63);
	}
	return result;
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
std::string ChallengeResponse::GetAllReportString()
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	const char* playerName = taPtr->Players[taPtr->LocalHumanPlayer_PlayerID].Name;

	std::string tdrawVersionString = GetTDrawVersionString();
	auto totalACrcAndFn = GetTotalACrc();
	auto tdrawCrcAndFn = GetTDrawCrc();
	auto tplayxCrcAndFn = GetTPlayXCrc();
	auto gp3CrcAndFn = GetGp3Crc();

	const int nDigits = 4;
	char totalACrcStr[nDigits + 1], tdrawCrcStr[nDigits + 1], tplayxCrcStr[nDigits + 1], gp3CrcStr[nDigits + 1];
	encodeInteger(std::get<0>(totalACrcAndFn), totalACrcStr, nDigits);
	encodeInteger(std::get<0>(tdrawCrcAndFn), tdrawCrcStr, nDigits);
	encodeInteger(std::get<0>(tplayxCrcAndFn), tplayxCrcStr, nDigits);
	encodeInteger(std::get<0>(gp3CrcAndFn), gp3CrcStr, nDigits);

	char buffer[100];
	std::sprintf(buffer, "%6.6s %s %5.5s %s %s %6.6s %s gp3 %s %s",
		std::get<1>(totalACrcAndFn).c_str(), totalACrcStr,
		std::get<1>(tdrawCrcAndFn).c_str(), tdrawVersionString.c_str(), tdrawCrcStr,
		std::get<1>(tplayxCrcAndFn).c_str(), tplayxCrcStr,
		gp3CrcStr,
		playerName);

	std::string result(buffer);
	if (result.size() > 63) {
		result = result.substr(0, 63);
	}
	return result;
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::LogGameFileLookup(const std::string & filename)
{
	std::ofstream fs(filename, std::ios::app);
	fs << "========== GameFilesLookup:\n";

	for (auto p : gamePathToHpiLookup) {
		if (endsWith(p.second, ".gp3") || endsWith(p.second, ".ccx") || endsWith(p.second, ".hpi") || endsWith(p.second, ".ufo")) {
			auto components = getFilenameComponents(p.second);
			fs << p.first << " -> " << std::get<1>(components) << '.' << std::get<2>(components) << '\n';
		}
		else {
			fs << p.first << " -> " << p.second << '\n';
		}
	}
}
#pragma code_seg(pop)

#pragma code_seg(push, CONCAT(".text$", STRINGIFY(RANDOM_CODE_SEG_NEXT)))
void ChallengeResponse::logResponses()
{
	for (auto it = m_responses.begin(); it != m_responses.end(); ++it)
	{
		unsigned dpid = it->first;
		PlayerStruct* player = FindPlayerByDPID(dpid);
		std::string name = player ? player->Name : "<unknown>";
		IDDrawSurface::OutptFmtTxt("[ChallengeResponse::logResponses] %s(%u/%x) modules=%d gamedata=%d",
			name.c_str(), dpid, dpid, it->second.modulesResponseReceived, it->second.gameDataResponseReceived);
	}
}
#pragma code_seg(pop)

