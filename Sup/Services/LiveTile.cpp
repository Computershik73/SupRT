//
// LiveTile.cpp
//

#include "pch.h"
#include "Services\LiveTile.h"

#include <mutex>

#include "Data\rows.h"
#include "Data\utf.h"

using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Data::Xml::Dom;
using namespace Windows::UI::Notifications;

namespace
{
	std::mutex g_lock;
	unsigned g_frames = 0;
	std::string g_last = "no TileState from the core yet";

	void Note(const std::string &line)
	{
		OutputDebugStringA(("LiveTile: " + line + "\n").c_str());
		std::lock_guard<std::mutex> hold(g_lock);
		g_last = line;
	}

	// ms-appdata URIs are percent-encoded (localFileUri); '&' still has to be escaped in XML.
	std::wstring Src(const std::string &localFolder, const std::string &path)
	{
		std::wstring out;
		std::wstring uri = sup::data::utf16(sup::data::localFileUri(localFolder, path));
		for (size_t i = 0; i < uri.size(); ++i)
		{
			out += uri[i] == L'&' ? std::wstring(L"&amp;") : std::wstring(1, uri[i]);
		}
		return out;
	}

	XmlDocument^ Xml(const std::wstring &text)
	{
		XmlDocument^ doc = ref new XmlDocument();
		doc->LoadXml(ref new String(text.c_str()));
		return doc;
	}
}

LiveTile::LiveTile(ControlClient &client, const std::string &localFolder)
	: _client(client), _localFolder(localFolder)
{
}

void LiveTile::Start()
{
	_client.SubscribeTile([this](const sup::wire::TileState &state) { Show(state); });
}

std::string LiveTile::Report()
{
	std::lock_guard<std::mutex> hold(g_lock);
	return "tile " + std::string(g_frames > 0 ? "ok " : "FAIL ") + std::to_string(g_frames) + " frames; " + g_last + "\n";
}

void LiveTile::Show(const sup::wire::TileState &state)
{
	{
		std::lock_guard<std::mutex> hold(g_lock);
		++g_frames;
	}
	Note(std::to_string(state.chats.size()) + " chats, " + std::to_string(state.unread) + " unread, medium " +
		sup::data::utf8(Src(_localFolder, state.mediumTile)) + " (" + state.mediumTile + ")");
	try
	{
		TileUpdater^ tile = TileUpdateManager::CreateTileUpdaterForApplication();
		BadgeUpdater^ badge = BadgeUpdateManager::CreateBadgeUpdaterForApplication();
		tile->EnableNotificationQueue(true);
		tile->Clear();
		if (state.chats.empty())
		{
			badge->Clear();
			return;
		}
		const std::wstring medium = Src(_localFolder, state.mediumTile), little = Src(_localFolder, state.smallTile);
		for (size_t i = state.wide.size(); i-- > 0;)
		{
			std::wstring xml = L"<tile><visual version=\"2\">"
				L"<binding template=\"TileSquare71x71Image\" branding=\"none\"><image id=\"1\" src=\"" + little + L"\"/></binding>"
				L"<binding template=\"TileSquare150x150Image\" branding=\"name\"><image id=\"1\" src=\"" + medium + L"\"/></binding>"
				L"<binding template=\"TileWide310x150Image\" branding=\"name\"><image id=\"1\" src=\"" +
				Src(_localFolder, state.wide[i]) + L"\"/></binding>"
				L"</visual></tile>";
			tile->Update(ref new TileNotification(Xml(xml)));
		}
		badge->Update(ref new BadgeNotification(Xml(L"<badge value=\"" + std::to_wstring(state.unread) + L"\"/>")));
		Note(std::to_string(state.wide.size()) + " cards put on the tile");
	}
	catch (Exception^ e)
	{
		// A tile that cannot be updated keeps what it shows; the next state tries again.
		char hr[16];
		sprintf_s(hr, "0x%08X", static_cast<unsigned>(e->HResult));
		Note(std::string("failed ") + hr + " " + sup::data::utf8(std::wstring(e->Message->Data())));
	}
}
