#include "config.h"
#include "DisplayBackend/FrontendWinApi.h"
#include "HudNotifications.h"
#if HARDWARE_RENDERER_ENABLE
#include "ModelRenderer.h"
#endif
#include "iddrawsurface.h"
#include "tamem.h"
#include "tafunctions.h"

#include <algorithm>
#include <cstring>

HudNotifications* HudNotifications::m_instance = nullptr;

HudNotifications* HudNotifications::GetInstance()
{
	if (!m_instance)
		m_instance = new HudNotifications();
	return m_instance;
}

HudLineId HudNotifications::AddLine(const std::string& key, std::string text)
{
	HudLineId id = m_nextId++;
	if (m_nextId == INVALID_HUD_LINE_ID)
		++m_nextId;
	m_lines[id] = { key, std::move(text) };
	return id;
}

void HudNotifications::UpdateLine(HudLineId id, std::string text)
{
	auto it = m_lines.find(id);
	if (it != m_lines.end())
		it->second.text = std::move(text);
}

void HudNotifications::RemoveLine(HudLineId id)
{
	if (id == INVALID_HUD_LINE_ID)
		return;
	m_lines.erase(id);
	// Clean up any group-token tracking (O(n) but groups are tiny).
	for (auto& kv : m_groupTokens)
	{
		auto& vec = kv.second;
		vec.erase(std::remove(vec.begin(), vec.end(), id), vec.end());
	}
}

void HudNotifications::SetLines(const std::string& key, std::vector<std::string> lines, uint32_t ms)
{
	ClearLines(key);
	for (auto& text : lines)
		m_groupTokens[key].push_back(AddLine(key, std::move(text)));
	if (ms)
		m_groupEnds[key] = GetTickCount() + ms;
}

void HudNotifications::ClearLines(const std::string& key)
{
	m_groupEnds.erase(key);
	auto it = m_groupTokens.find(key);
	if (it != m_groupTokens.end())
	{
		for (HudLineId id : it->second)
			m_lines.erase(id);
		m_groupTokens.erase(it);
	}
}

void HudNotifications::Blit(LPVOID lpSurfaceMem, int dwWidth, int dwHeight, int lPitch)
{
#if HARDWARE_RENDERER_ENABLE
	const char* modelStatus = ModelRenderer::StatusText();
	if (lpSurfaceMem == nullptr || (m_lines.empty() && !modelStatus))
		return;
#else
	if (lpSurfaceMem == nullptr || m_lines.empty())
		return;
#endif
	if (DataShare->TAProgress != TAInGame)
		return;

	for (auto it = m_groupEnds.begin(); it != m_groupEnds.end();)
	{
		const auto group = it++;        // ClearLines erases it
		if ((int32_t)(GetTickCount() - group->second) >= 0)
			ClearLines(std::string(group->first));
	}

	TAProgramStruct* programPtr = *(TAProgramStruct**)0x0051fbd0;
	TAdynmemStruct*  taPtr      = *(TAdynmemStruct**)0x00511de8;

	OFFSCREEN offscreen;
	std::memset(&offscreen, 0, sizeof(offscreen));
	offscreen.Height            = dwHeight;
	offscreen.Width             = lPitch;
	offscreen.lPitch            = lPitch;
	offscreen.lpSurface         = lpSurfaceMem;
	offscreen.ScreenRect.left   = 0;
	offscreen.ScreenRect.right  = dwWidth;
	offscreen.ScreenRect.top    = 0;
	offscreen.ScreenRect.bottom = dwHeight;

	programPtr->fontHandle      = (unsigned char*)taPtr->COMIXFontHandle;
	programPtr->fontFrontColour = taPtr->desktopGUI.RadarObjecColor[15];
	programPtr->fontBackColour  = programPtr->fontAlpha;
	int fontHeight = programPtr->fontHandle[0];

	bool clockMode = (taPtr->SoftwareDebugMode & softwaredebugmode::Clock) != 0;
#if HARDWARE_RENDERER_ENABLE
	// Reserve the stock information rows while Space is held. Shift the whole
	// notification stack so its own lines cannot collide with one another.
	const int stockInfoRows = (DisplayFrontend::GetAsyncKeyState(VK_SPACE) & 0x8000) ? 3 : 0;
#endif

	// Collect all lines sorted by (key, id): key-alphabetical then insertion order.
	// "challenge" sorts before "vote", so challenge lines occupy the lower slots.
	std::vector<std::pair<std::pair<std::string, HudLineId>, const std::string*>> sorted;
	sorted.reserve(m_lines.size());
	for (auto& kv : m_lines)
		sorted.push_back({{ kv.second.key, kv.first }, &kv.second.text});
#if HARDWARE_RENDERER_ENABLE
	const std::string modelLine = modelStatus ? modelStatus : "";
	if (modelStatus)
		sorted.push_back({{"renderer-models", INVALID_HUD_LINE_ID}, &modelLine});
#endif
	std::sort(sorted.begin(), sorted.end());

	for (int n = 0; n < (int)sorted.size(); ++n)
	{
#if HARDWARE_RENDERER_ENABLE
		int yOff = dwHeight - fontHeight * (n - 1 + stockInfoRows) - 64;
#else
		int yOff = dwHeight - fontHeight * (n - 1) - 64;
#endif
		if (clockMode)
			yOff -= fontHeight;
		DrawTextInScreen(&offscreen,
			const_cast<char*>(sorted[n].second->c_str()),
			129, yOff, -1);
	}
}
