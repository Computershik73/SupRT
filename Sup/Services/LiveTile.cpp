//
// LiveTile.cpp
//

#include "pch.h"
#include "Services\LiveTile.h"

#include "Data\rows.h"
#include "Data\utf.h"

using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Data::Xml::Dom;
using namespace Windows::UI::Notifications;

namespace
{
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

void LiveTile::Show(const sup::wire::TileState &state)
{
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
				L"<binding template=\"TileWide310x150Image\" branding=\"none\"><image id=\"1\" src=\"" +
				Src(_localFolder, state.wide[i]) + L"\"/></binding>"
				L"</visual></tile>";
			tile->Update(ref new TileNotification(Xml(xml)));
		}
		badge->Update(ref new BadgeNotification(Xml(L"<badge value=\"" + std::to_wstring(state.unread) + L"\"/>")));
	}
	catch (Exception^)
	{
		// A tile that cannot be updated keeps what it shows; the next state tries again.
	}
}
